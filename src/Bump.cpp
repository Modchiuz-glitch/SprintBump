#include "Bump.h"
#include "Actors.h"
#include "React.h"
#include "Settings.h"

namespace
{
	using Clock = std::chrono::steady_clock;

	enum class Kind
	{
		kNone,
		kPerson,
		kChild,
		kDog,
		kSmall,  // падает
		kCow,    // крупные: только шатаются на спринте
		kHorse,
		kLarge
	};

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
	constexpr float kNpcRunSpeed = 220.0f;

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

	bool IsPerson(Kind a_kind) { return a_kind == Kind::kPerson || a_kind == Kind::kChild; }
	bool IsLarge(Kind a_kind) { return a_kind == Kind::kCow || a_kind == Kind::kHorse || a_kind == Kind::kLarge; }

	Kind KindOf(RE::Actor* a_actor)
	{
		if (a_actor->IsChild()) {
			return Kind::kChild;
		}
		if (a_actor->HasKeywordString("ActorTypeNPC"sv)) {
			return Kind::kPerson;
		}
		const auto race = a_actor->GetRace();
		if (!race || a_actor->HasKeywordString("ActorTypeDragon"sv)) {
			return Kind::kNone;  // ragdoll у драконов ломается
		}
		std::string name = race->formEditorID.c_str();
		std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const auto has = [&](std::string_view a_part) { return name.find(a_part) != std::string::npos; };
		if (has("dog")) {
			return Kind::kDog;
		}
		for (const auto part : { "chicken"sv, "fox"sv, "hare"sv, "rabbit"sv, "goat"sv, "skeever"sv, "mudcrab"sv }) {
			if (has(part)) {
				return Kind::kSmall;
			}
		}
		if (has("cow")) {
			return Kind::kCow;
		}
		if (has("horse")) {
			return Kind::kHorse;
		}
		return Kind::kLarge;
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
		case Kind::kSmall:
			return Settings::smallAnimals != 0;
		case Kind::kCow:
			return Settings::cows != 0;
		case Kind::kHorse:
			return Settings::horses != 0;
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

	// Тот, кто врезался, падает, если второй выше уровнем и в тяжелой броне
	bool Outclasses(RE::Actor* a_other, RE::Actor* a_runner)
	{
		return Settings::levelClash && a_other->GetLevel() > a_runner->GetLevel() && Actors::IsWearingHeavy(a_other);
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

	// Крупные животные длиннее человека, поэтому дотянуться до их центра труднее
	float ReachFor(RE::Actor* a_target, Kind a_kind)
	{
		const float reach = static_cast<float>(Settings::radius.load());
		if (a_kind == Kind::kPerson || a_kind == Kind::kChild) {
			return reach;
		}
		const float half = (a_target->GetBoundMax().y - a_target->GetBoundMin().y) * 0.5f;
		return reach + std::clamp(half - 30.0f, 0.0f, 100.0f);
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
	void PushLying(RE::PlayerCharacter* a_player, RE::Actor* a_target, float a_dirX, float a_dirY, Clock::time_point a_now)
	{
		if (!Settings::repush) {
			return;
		}
		auto& last = repushes[a_target->GetFormID()];
		if (a_now - last <= 1s) {
			return;
		}
		last = a_now;
		const bool pushed = Actors::Impulse(a_target, a_dirX, a_dirY, static_cast<float>(Settings::lyingImpulse.load()));
		if (Settings::debugLog) {
			SKSE::log::info("Push lying {:08X}: {}", a_target->GetFormID(), pushed);
		}
		React::PlayBump(a_target);
		SlowDown(a_player, a_now);
	}

	// Игрок врезался в более сильного в тяжелой броне и падает сам
	void KnockPlayer(RE::PlayerCharacter* a_player, RE::Actor* a_target, Clock::time_point a_now)
	{
		StartPause(a_target->GetFormID(), a_now);
		React::PlayBump(a_target);
		Actors::Push(a_target, a_player, static_cast<float>(Settings::force.load()));
		React::SayLater(a_target);
		if (Settings::debugLog) {
			SKSE::log::info("Player knocked down by {:08X}", a_target->GetFormID());
		}
	}

	// Спринт
	void Hit(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind, Clock::time_point a_now)
	{
		const auto id = a_target->GetFormID();
		if (a_target->IsInCombat() || !Actors::IsStanding(a_target) || React::IsBusy(a_target) ||
			IsPaused(pausedUntil, id, a_now)) {
			return;
		}
		const bool seated = IsSeated(a_target);
		if (seated && (!Settings::seated || IsLarge(a_kind))) {
			return;
		}
		if (a_kind == Kind::kPerson && !seated && Outclasses(a_target, a_player)) {
			KnockPlayer(a_player, a_target, a_now);
			return;
		}

		// пауза начинается и при неудачном броске: один бросок за столкновение
		StartPause(id, a_now);
		const int chance = ChanceFor(a_target);
		const bool success = Roll(chance);
		if (Settings::debugLog) {
			SKSE::log::info("Bump {:08X}: chance {}%, success {}", id, chance, success);
		}
		if (!success) {
			return;
		}

		// чтобы толчок лежащего не сработал сразу вслед за падением
		repushes[id] = a_now + std::chrono::milliseconds(Settings::staggerDelay.load());

		// дети, животные, спутники и стража после падения не дерутся
		const bool canReact = a_kind == Kind::kPerson && !a_target->IsPlayerTeammate() && !a_target->IsGuard();
		const bool heavy = !Settings::armorMode || Actors::IsWearingHeavy(a_player);

		if (!seated || heavy || Settings::seatedLight) {
			React::PlayBump(a_target);
			SlowDown(a_player, a_now);
		}

		if (IsLarge(a_kind)) {
			React::Stagger(a_player, a_target);
		} else if (!IsPerson(a_kind)) {
			React::Knockdown(a_player, a_target, false);  // мелкие падают при любой броне
		} else if (seated) {
			// из мебели шатание не проигрывается
			if (heavy || Settings::seatedLight) {
				React::Knockdown(a_player, a_target, canReact);
			}
		} else if (!Settings::armorMode) {
			React::Knockdown(a_player, a_target, canReact);
		} else if (heavy) {
			React::StaggerThenKnockdown(a_player, a_target, canReact);
		} else {
			React::Stagger(a_player, a_target);
		}
	}

	// Обычный бег: только шатание, повторяется пока игрок бежит в NPC
	void RunHit(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind, Clock::time_point a_now)
	{
		const auto id = a_target->GetFormID();
		if (IsLarge(a_kind) || a_target->IsInCombat() || !Actors::IsStanding(a_target) || React::IsBusy(a_target) ||
			IsSeated(a_target) || IsPaused(runPausedUntil, id, a_now)) {
			return;
		}
		if (a_kind == Kind::kPerson && !IsPaused(pausedUntil, id, a_now) && Outclasses(a_target, a_player)) {
			KnockPlayer(a_player, a_target, a_now);
			return;
		}
		runPausedUntil[id] = a_now + std::chrono::seconds(Settings::runCooldown.load());
		if (!Settings::runStagger || !Roll(Settings::runChance)) {
			return;
		}
		if (Settings::debugLog) {
			SKSE::log::info("Run bump {:08X}", id);
		}
		React::PlayBump(a_target);
		SlowDown(a_player, a_now);
		React::Stagger(a_player, a_target, static_cast<float>(Settings::runStrength.load()) / 100.0f);
	}

	// NPC на бегу врезался в игрока, который выше уровнем и в тяжелой броне
	void NpcRam(RE::PlayerCharacter* a_player, RE::Actor* a_target, const Track& a_track, Clock::time_point a_now)
	{
		const auto to = a_player->GetPosition() - a_target->GetPosition();
		const float distance = std::hypot(to.x, to.y);
		const float speed = std::hypot(a_track.vx, a_track.vy);
		if (distance < 1.0f || distance > static_cast<float>(Settings::radius.load()) || speed < kNpcRunSpeed ||
			(a_track.vx * to.x + a_track.vy * to.y) / (speed * distance) < 0.7f) {
			return;
		}
		const auto id = a_target->GetFormID();
		if (a_target->IsPlayerTeammate() || a_target->IsInCombat() || !Actors::IsStanding(a_target) || React::IsBusy(a_target) ||
			IsPaused(pausedUntil, id, a_now) || !Outclasses(a_player, a_target)) {
			return;
		}
		StartPause(id, a_now);
		React::PlayBump(a_target);
		React::Knockdown(a_player, a_target, !a_target->IsGuard());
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
			const auto pos = BodyPosition(target, lying);
			const float dx = pos.x - origin.x;
			const float dy = pos.y - origin.y;
			const float distance = std::sqrt(dx * dx + dy * dy);
			// сначала дешевая проверка расстояния, потом ключевые слова
			if (distance > 260.0f || distance < 1.0f || std::abs(pos.z - origin.z) > 100.0f) {
				continue;
			}
			if (target->IsDead() || target->IsGhost() || target->IsOnMount() || target->IsBeingRidden() ||
				(Settings::skipFollowers && target->IsPlayerTeammate())) {
				continue;
			}
			const auto kind = KindOf(target);
			if (!IsAllowed(kind)) {
				continue;
			}
			const auto& track = Measure(target, now);
			if (kind == Kind::kPerson && !inCombat && !lying) {
				NpcRam(a_player, target, track, now);
			}
			if (!running || distance > ReachFor(target, kind) ||
				(dx * forwardX + dy * forwardY) / distance < 0.5f) {  // не впереди
				continue;
			}
			if (lying) {
				PushLying(a_player, target, dx / distance, dy / distance, now);
			} else if (inCombat) {
				continue;
			} else if (sprinting) {
				Hit(a_player, target, kind, now);
			} else {
				RunHit(a_player, target, kind, now);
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
