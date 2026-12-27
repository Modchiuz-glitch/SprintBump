#include "Bump.h"
#include "Actors.h"
#include "React.h"
#include "Sway.h"
#include "Settings.h"

namespace
{
	using Clock = std::chrono::steady_clock;
	using Actors::IsLarge;
	using Actors::IsPerson;
	using Actors::Kind;
	using Actors::KindOf;

	// До какого момента NPC не реагирует на спринт и на обычный бег
	std::unordered_map<RE::FormID, Clock::time_point> pausedUntil;
	std::unordered_map<RE::FormID, Clock::time_point> runPausedUntil;
	// Когда лежащего толкали в последний раз
	std::unordered_map<RE::FormID, Clock::time_point> repushes;

	// Фактическое движение: позиция в прошлый замер
	struct Track
	{
		RE::NiPoint3      pos;
		Clock::time_point time{};
		float             vx{ 0.0f };
		float             vy{ 0.0f };
	};
	std::unordered_map<RE::FormID, Track> tracks;
	Clock::time_point                     playerMoved{};
	float                                 playerYaw{ 0.0f };

	float             slowApplied{ 0.0f };
	Clock::time_point slowUntil{};

	constexpr float kRunSpeed = 170.0f;     // быстрее шага

	// Скорость по горизонтали, замер не чаще раза в 50 мс
	const Track& Measure(RE::Actor* a_actor, Clock::time_point a_now)
	{
		auto& track = tracks[a_actor->GetFormID()];
		const auto pos = a_actor->GetPosition();
		const float dt = std::chrono::duration<float>(a_now - track.time).count();
		if (dt >= 0.05f) {
			const bool fresh = dt < 0.3f;
			track.vx = fresh ? (pos.x - track.pos.x) / dt : 0.0f;
			track.vy = fresh ? (pos.y - track.pos.y) / dt : 0.0f;
			if (std::hypot(track.vx, track.vy) > 2000.0f) {  // телепорт
				track.vx = track.vy = 0.0f;
			}
			track.pos = pos;
			track.time = a_now;
		}
		return track;
	}

	// SpeedMult применяется только после пересчета веса
	void ModSpeed(RE::PlayerCharacter* a_player, float a_delta)
	{
		const auto values = a_player->AsActorValueOwner();
		values->ModActorValue(RE::ActorValue::kSpeedMult, a_delta);
		values->ModActorValue(RE::ActorValue::kCarryWeight, 0.1f);
		values->ModActorValue(RE::ActorValue::kCarryWeight, -0.1f);
	}

	void SlowDown(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		if (!Settings::slow) {
			return;
		}
		slowUntil = a_now + std::chrono::milliseconds(Settings::slowMs.load());
		if (slowApplied == 0.0f) {
			slowApplied = static_cast<float>(Settings::slowPercent.load());
			ModSpeed(a_player, -slowApplied);
		}
	}

	void RestoreSpeed(RE::PlayerCharacter* a_player)
	{
		if (slowApplied != 0.0f) {
			ModSpeed(a_player, slowApplied);
			slowApplied = 0.0f;
		}
	}


	// Насколько сильно шатается игрок, врезавшись в крупное существо
	float PlayerStaggerFor(Kind a_kind)
	{
		const auto percent = [a_kind]() {
			switch (a_kind) {
			case Kind::kDragon:
				return Settings::pushDragon.load();
			case Kind::kGiant:
				return Settings::pushGiant.load();
			case Kind::kMammoth:
				return Settings::pushMammoth.load();
			case Kind::kHorker:
				return Settings::pushHorker.load();
			case Kind::kBeast:
				return Settings::pushBeast.load();
			case Kind::kCow:
				return Settings::pushCow.load();
			case Kind::kHorse:
				return Settings::pushHorse.load();
			default:
				return Settings::pushOther.load();
			}
		}();
		return static_cast<float>(percent) / 100.0f;
	}

	bool IsAllowed(Kind a_kind)
	{
		switch (a_kind) {
		case Kind::kPerson:
			return true;
		case Kind::kChild:
			return Settings::children != 0;
		case Kind::kDog:
			return Settings::dogs != 0;
		case Kind::kChicken:
		case Kind::kSmall:
			return Settings::smallAnimals != 0;
		case Kind::kCow:
			return Settings::cows != 0;
		case Kind::kHorse:
			return Settings::horses != 0;
		case Kind::kDragon:
		case Kind::kGiant:
		case Kind::kMammoth:
		case Kind::kHorker:
		case Kind::kBeast:
		case Kind::kLarge:
			return Settings::largeCreatures != 0;
		default:
			return false;
		}
	}

	// Общее состояние игрока. Бой проверяется отдельно.
	bool PlayerCanBump(RE::PlayerCharacter* a_player)
	{
		const auto ui = RE::UI::GetSingleton();
		if (!ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) {
			return false;  // меню или диалог
		}
		const auto state = a_player->AsActorState();
		return !state->IsSneaking() &&
		       !a_player->IsDead() &&
		       Actors::IsStanding(a_player);
	}

	// Игрок действительно бежит: фактически двигался в последние полсекунды,
	// клавиша (стик) движения нажата и это не шаг. Стоящий на месте не проходит.
	bool PlayerIsRunning(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		const auto& track = Measure(a_player, a_now);
		if (std::hypot(track.vx, track.vy) > kRunSpeed) {
			playerMoved = a_now;
			playerYaw = std::atan2(track.vx, track.vy);  // куда движемся на самом деле
		}
		const auto controls = RE::PlayerControls::GetSingleton();
		if (!controls || a_player->AsActorState()->IsWalking()) {
			return false;
		}
		const auto input = controls->data.moveInputVec;
		const bool pressed = a_player->AsActorState()->IsSprinting() || input.x * input.x + input.y * input.y >= 0.36f;
		return pressed && a_now - playerMoved < 500ms;
	}

	int ChanceFor(RE::Actor* a_target)
	{
		switch (Actors::TemperOf(a_target, Settings::strongLevel)) {
		case Actors::Temper::kCowardly:
			return Settings::chanceCowardly;
		case Actors::Temper::kBrave:
			return Settings::chanceStrong;
		default:
			return Settings::chanceNormal;
		}
	}

	bool Roll(int a_percent)
	{
		static std::mt19937 rng{ std::random_device{}() };
		return std::uniform_int_distribution<int>{ 1, 100 }(rng) <= a_percent;
	}

	// Точка касания и дистанция. У NPC и мелких это центр. Крупное существо длинное,
	// поэтому меряем до ближайшей точки на его "хребте", а не добавляем всю длину
	// во все стороны (из-за этого столкновение срабатывало за пару шагов).
	float ReachFor(RE::Actor* a_target, Kind a_kind, const RE::NiPoint3& a_from, RE::NiPoint3& a_point)
	{
		if (IsPerson(a_kind)) {
			return static_cast<float>(Settings::radiusNpc.load());
		}
		float reach = static_cast<float>(Settings::radiusCreature.load());
		if (!IsLarge(a_kind)) {
			return reach;
		}
		const auto min = a_target->GetBoundMin();
		const auto max = a_target->GetBoundMax();
		const float scale = a_target->GetScale();
		const float halfLength = (max.y - min.y) * 0.5f * scale;
		float halfWidth = std::clamp((max.x - min.x) * 0.5f * scale, 0.0f, halfLength > 0.0f ? halfLength : 0.0f);
		float minGirth = 0.0f;
		if (a_kind == Kind::kDragon) {
			minGirth = 90.0f;
		} else if (a_kind == Kind::kMammoth) {
			minGirth = 70.0f;
		} else if (a_kind == Kind::kGiant) {
			minGirth = 25.0f;
		}
		const float size = static_cast<float>(Settings::largeSize.load()) / 100.0f;
		const float spine = std::clamp(halfLength - halfWidth, 0.0f, 300.0f);
		const float girth = std::max(std::clamp(halfWidth - 30.0f, 0.0f, 120.0f), minGirth);

		const float yaw = a_target->GetAngleZ();
		const float axisX = std::sin(yaw);
		const float axisY = std::cos(yaw);
		const float along = std::clamp((a_from.x - a_point.x) * axisX + (a_from.y - a_point.y) * axisY, -spine, spine);
		a_point.x += axisX * along;
		a_point.y += axisY * along;
		return reach + girth * size;
	}

	bool IsSeated(RE::Actor* a_actor)
	{
		return a_actor->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal;
	}

	void StartPause(RE::FormID a_id, Clock::time_point a_now)
	{
		pausedUntil[a_id] = a_now + std::chrono::seconds(Settings::cooldown.load());
		runPausedUntil[a_id] = a_now + std::chrono::seconds(Settings::runCooldown.load());
	}

	bool IsPaused(const std::unordered_map<RE::FormID, Clock::time_point>& a_map, RE::FormID a_id, Clock::time_point a_now)
	{
		const auto it = a_map.find(a_id);
		return it != a_map.end() && a_now < it->second;
	}

	// Лежащего толкаем импульсом, без броска шанса, не чаще раза в секунду
	void PushLying(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind, float a_dirX, float a_dirY,
		Clock::time_point a_now)
	{
		if (!Settings::repush) {
			return;
		}
		auto& last = repushes[a_target->GetFormID()];
		if (a_now - last <= 1s) {
			return;
		}
		last = a_now;
		const int impulse = IsPerson(a_kind) ? Settings::lyingImpulseNpc.load() : Settings::lyingImpulseCreature.load();
		const bool pushed = Actors::Impulse(a_target, a_dirX, a_dirY, static_cast<float>(impulse));
		if (Settings::debugLog) {
			SKSE::log::info("Push lying {:08X}: {}", a_target->GetFormID(), pushed);
		}
		React::PlayImpact(a_target, true);
		SlowDown(a_player, a_now);
	}

	void ShakeCameraFor(RE::PlayerCharacter* a_player, Kind a_kind, bool a_sprint)
	{
		React::ShakePlayer(a_player, !IsPerson(a_kind), a_sprint);
	}

	// Шатание NPC или мелкого существа со своим шансом и силой
	void TryStagger(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind)
	{
		const bool person = IsPerson(a_kind);
		if (Roll(person ? Settings::sprintChanceNpc : Settings::sprintChanceCreature)) {
			const int strength = person ? Settings::sprintStrengthNpc.load() : Settings::sprintStrengthCreature.load();
			React::Stagger(a_player, a_target, static_cast<float>(strength) / 100.0f);
		}
	}

	// Спринт
	void Hit(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind, float a_side, Clock::time_point a_now)
	{
		const auto id = a_target->GetFormID();
		if (a_target->IsInCombat() || !Actors::IsStanding(a_target) || React::IsBusy(a_target) ||
			IsPaused(pausedUntil, id, a_now)) {
			return;
		}
		const bool seated = IsSeated(a_target);
		if (seated && !Settings::seated) {
			return;
		}
		StartPause(id, a_now);

		// крупное существо стоит как стена: шатается только игрок, спринт прерывается
		if (IsLarge(a_kind)) {
			React::StaggerPlayer(a_player, a_target, PlayerStaggerFor(a_kind));
			ShakeCameraFor(a_player, a_kind, true);
			return;
		}

		ShakeCameraFor(a_player, a_kind, true);
		SlowDown(a_player, a_now);

		const bool person = IsPerson(a_kind);
		if (person) {
			Sway::Start(true, a_side);
		}
		// дети, животные, спутники и стража после падения не дерутся
		const bool canReact = a_kind == Kind::kPerson && !a_target->IsPlayerTeammate() && !a_target->IsGuard();

		// NPC сбивает с ног только игрок в тяжелой броне
		const bool playerHeavy = Actors::IsWearingHeavy(a_player);
		const bool targetHeavy = person && Actors::IsWearingHeavy(a_target);
		const int targetLevel = a_target->GetLevel();
		const int playerLevel = a_player->GetLevel();

		// оба в тяжелой броне и NPC намного выше уровнем: падают оба
		if (Settings::levelClash && playerHeavy && targetHeavy && targetLevel - playerLevel >= Settings::levelDiff) {
			if (Settings::debugLog) {
				SKSE::log::info("Both fall {:08X}: level {} vs {}", id, targetLevel, playerLevel);
			}
			repushes[id] = a_now + 500ms;
			React::Knockdown(a_player, a_target, canReact);
			Actors::Push(a_target, a_player, static_cast<float>(Settings::forceNpc.load()));
			return;
		}

		const bool fall = person ? playerHeavy && Roll(ChanceFor(a_target)) : Roll(Settings::chanceCreature);
		if (Settings::debugLog) {
			SKSE::log::info("Bump {:08X}: level {} vs {}, player heavy {}, creature {}, fall {}", id, targetLevel,
				playerLevel, playerHeavy, !person, fall);
		}
		if (!fall) {
			TryStagger(a_player, a_target, a_kind);
			return;
		}

		// чтобы толчок лежащего не сработал сразу вслед за падением
		repushes[id] = a_now + std::chrono::milliseconds(Settings::staggerDelay.load() + 500);
		if (seated || !person) {
			React::Knockdown(a_player, a_target, canReact);
		} else {
			React::StaggerThenKnockdown(a_player, a_target, canReact,
				static_cast<float>(Settings::sprintStrengthNpc.load()) / 100.0f);
		}
	}

	// Обычный бег: шатание; курицы падают; крупные только трясут камеру
	void RunHit(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind, float a_side, Clock::time_point a_now)
	{
		const auto id = a_target->GetFormID();
		if (a_target->IsInCombat() || !Actors::IsStanding(a_target) || React::IsBusy(a_target) ||
			(IsSeated(a_target) && !Settings::seated) || IsPaused(runPausedUntil, id, a_now)) {
			return;
		}
		const bool fall = (a_kind == Kind::kChicken && Settings::chickenRunFall) ||
		                  (a_kind == Kind::kSmall && Settings::smallRunFall);
		if (!fall && !Settings::runStagger) {
			return;
		}
		runPausedUntil[id] = a_now + std::chrono::seconds(Settings::runCooldown.load());

		if (IsLarge(a_kind)) {
			ShakeCameraFor(a_player, a_kind, false);
			return;
		}
		if (fall) {
			if (Settings::debugLog) {
				SKSE::log::info("Run fall {:08X}", id);
			}
			ShakeCameraFor(a_player, a_kind, false);
			repushes[id] = a_now + 500ms;
			React::Knockdown(a_player, a_target, false);
			return;
		}

		const bool person = IsPerson(a_kind);
		if (!Roll(person ? Settings::runChanceNpc : Settings::runChanceCreature)) {
			return;
		}
		if (Settings::debugLog) {
			SKSE::log::info("Run bump {:08X}", id);
		}
		ShakeCameraFor(a_player, a_kind, false);
		if (person) {
			Sway::Start(false, a_side);
		}
		SlowDown(a_player, a_now);
		const int strength = person ? Settings::runStrengthNpc.load() : Settings::runStrengthCreature.load();
		React::Stagger(a_player, a_target, static_cast<float>(strength) / 100.0f);
	}

	// Где тело на самом деле: у лежащего позиция ссылки отстает от ragdoll
	RE::NiPoint3 BodyPosition(RE::Actor* a_actor, bool a_lying)
	{
		if (a_lying) {
			if (const auto root = a_actor->Get3D()) {
				if (const auto pelvis = root->GetObjectByName("NPC Pelvis [Pelv]")) {
					return pelvis->world.translate;
				}
			}
		}
		return a_actor->GetPosition();
	}

	void CheckContacts(RE::PlayerCharacter* a_player)
	{
		const auto now = Clock::now();
		if (slowApplied != 0.0f && now >= slowUntil) {
			RestoreSpeed(a_player);
		}
		if (!Settings::enabled || !PlayerCanBump(a_player)) {
			return;
		}
		const bool running = PlayerIsRunning(a_player, now);
		const bool sprinting = running && a_player->AsActorState()->IsSprinting();
		// в настоящем бою мод выключен; в кулачной драке можно толкать только лежащих
		const bool inCombat = a_player->IsInCombat();
		if (inCombat && !React::IsOnlyBrawl(a_player)) {
			return;
		}
		const auto lists = RE::ProcessLists::GetSingleton();
		if (!lists) {
			return;
		}

		const auto origin = a_player->GetPosition();
		const float forwardX = std::sin(playerYaw);
		const float forwardY = std::cos(playerYaw);

		for (const auto& actorHandle : lists->highActorHandles) {
			const auto actor = actorHandle.get();
			const auto target = actor.get();
			if (!target || target == a_player || !target->Is3DLoaded()) {
				continue;
			}

			const bool lying = Actors::IsLyingRagdoll(target);
			auto pos = BodyPosition(target, lying);
			// сначала дешевая проверка расстояния, потом ключевые слова
			if (std::hypot(pos.x - origin.x, pos.y - origin.y) > 800.0f || std::abs(pos.z - origin.z) > 100.0f) {
				continue;
			}
			if (target->IsDead() || target->IsGhost() || target->IsOnMount() || target->IsBeingRidden() ||
				(Settings::skipFollowers && target->IsPlayerTeammate())) {
				continue;
			}
			const auto kind = KindOf(target);
			if (!IsAllowed(kind) || !running) {
				continue;
			}
			const float reach = ReachFor(target, kind, origin, pos);
			const float dx = pos.x - origin.x;
			const float dy = pos.y - origin.y;
			const float distance = std::sqrt(dx * dx + dy * dy);
			if (distance < 1.0f || distance > reach || (dx * forwardX + dy * forwardY) / distance < 0.5f) {  // не впереди
				continue;
			}
			// > 0: тот, в кого врезались, справа от игрока
			const float side = (dx * forwardY - dy * forwardX) / distance;
			if (lying) {
				if (!IsLarge(kind)) {
					PushLying(a_player, target, kind, dx / distance, dy / distance, now);
				}
			} else if (inCombat) {
				continue;
			} else if (sprinting) {
				Hit(a_player, target, kind, side, now);
			} else {
				RunHit(a_player, target, kind, side, now);
			}
		}
	}

	struct PlayerUpdateHook
	{
		static void thunk(RE::PlayerCharacter* a_player, float a_delta)
		{
			func(a_player, a_delta);
			CheckContacts(a_player);
			React::Update(a_player);
		}
		static inline REL::Relocation<decltype(thunk)> func;
	};
}

namespace Bump
{
	void Install()
	{
		REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
		PlayerUpdateHook::func = vtbl.write_vfunc(0xAD, PlayerUpdateHook::thunk);
		Sway::Install();
		SKSE::log::info("Player update hook installed");
	}

	void Reset()
	{
		pausedUntil.clear();
		runPausedUntil.clear();
		repushes.clear();
		tracks.clear();
		playerMoved = {};
		slowApplied = 0.0f;  // значения игрока придут из сейва
		React::Reset();
		Sway::Reset();
	}

	void BeforeSave()
	{
		if (const auto player = RE::PlayerCharacter::GetSingleton()) {
			RestoreSpeed(player);
		}
	}

	void Pause(RE::FormID a_id)
	{
		StartPause(a_id, Clock::now());
	}
}
