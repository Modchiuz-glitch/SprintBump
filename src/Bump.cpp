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
		kCow,
		kHorse,
		kCreature
	};

	// Раньше этого момента NPC не реагирует: отдельно на спринт и на бег.
	// Время считается от самой реакции, а не от последнего касания.
	std::unordered_map<RE::FormID, Clock::time_point> nextSprint;
	std::unordered_map<RE::FormID, Clock::time_point> nextRun;
	// Последний кадр, когда игрок в движении касался NPC
	std::unordered_map<RE::FormID, Clock::time_point> touches;
	// Когда лежащего толкали в последний раз
	std::unordered_map<RE::FormID, Clock::time_point> repushes;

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
		if (name.find("dog") != std::string::npos) {
			return Kind::kDog;
		}
		if (name.find("cow") != std::string::npos) {
			return Kind::kCow;
		}
		if (name.find("horse") != std::string::npos) {
			return Kind::kHorse;
		}
		return Kind::kCreature;
	}

	bool IsAllowed(Kind a_kind)
	{
		switch (a_kind) {
		case Kind::kPerson:
			return true;
		case Kind::kChild:
			return Settings::children != 0;
		case Kind::kDog:
			return Settings::dogs;
		case Kind::kCow:
			return Settings::cows;
		case Kind::kHorse:
			return Settings::horses;
		case Kind::kCreature:
			return Settings::otherCreatures;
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

	// Настоящее перемещение игрока: клавиши могут "залипать", а позиция не врет
	RE::NiPoint3      lastPosition;
	Clock::time_point lastSample{};
	Clock::time_point lastFast{};

	void TrackMovement(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		const std::chrono::duration<float> passed = a_now - lastSample;
		if (passed.count() < 0.05f) {
			return;
		}
		const auto position = a_player->GetPosition();
		const float dx = position.x - lastPosition.x;
		const float dy = position.y - lastPosition.y;
		const float speed = std::sqrt(dx * dx + dy * dy) / passed.count();
		if (passed.count() < 0.5f && speed > 150.0f && speed < 2000.0f) {  // быстрее шага, не телепорт
			lastFast = a_now;
		}
		lastPosition = position;
		lastSample = a_now;
	}

	// Игрок сам движется не шагом. a_yaw получает направление движения.
	bool PlayerIsMoving(RE::PlayerCharacter* a_player, float& a_yaw)
	{
		const auto controls = RE::PlayerControls::GetSingleton();
		const auto state = a_player->AsActorState();
		const auto& bits = state->actorState1;
		if (!controls || state->IsWalking() ||
			!(bits.movingForward || bits.movingBack || bits.movingLeft || bits.movingRight)) {
			return false;
		}
		const auto input = controls->data.moveInputVec;
		if (input.x * input.x + input.y * input.y < 0.36f) {
			return false;  // стоит или чуть наклоняет стик
		}
		// от первого лица и с оружием в руках персонаж может бежать боком и назад
		const auto camera = RE::PlayerCamera::GetSingleton();
		if ((camera && camera->IsInFirstPerson()) || state->IsWeaponDrawn()) {
			a_yaw += std::atan2(input.x, input.y);
		}
		return true;
	}

	// Куры, лисы, зайцы и прочая мелочь: только они из животных падают
	bool IsSmallAnimal(RE::Actor* a_actor, Kind a_kind)
	{
		if (a_kind != Kind::kCreature) {
			return false;  // собаки, коровы и лошади считаются крупными
		}
		const auto race = a_actor->GetRace();
		std::string name = race ? race->formEditorID.c_str() : "";
		std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		for (const auto small : { "chicken", "fox", "hare", "rabbit", "skeever", "mudcrab" }) {
			if (name.find(small) != std::string::npos) {
				return true;
			}
		}
		const float height = a_actor->GetBoundMax().z - a_actor->GetBoundMin().z;
		return height > 0.0f && height <= 70.0f;
	}

	// У лежащего позиция NPC отстает от тела, поэтому берем таз модели
	RE::NiPoint3 BodyPosition(RE::Actor* a_actor)
	{
		if (const auto root = a_actor->Get3D()) {
			static const RE::BSFixedString pelvis{ "NPC Pelvis [Pelv]" };
			if (const auto node = root->GetObjectByName(pelvis)) {
				return node->world.translate;
			}
			return root->worldBound.center;
		}
		return a_actor->GetPosition();
	}

	bool IsWearingHeavy(RE::PlayerCharacter* a_player)
	{
		const auto armor = a_player->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody);
		return armor && armor->IsHeavyArmor();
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

	// Толчок на спринте
	void Hit(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind, bool a_inBrawl, Clock::time_point a_now)
	{
		const auto id = a_target->GetFormID();
		const bool person = a_kind == Kind::kPerson || a_kind == Kind::kChild;
		const bool small = IsSmallAnimal(a_target, a_kind);
		// дети, животные, спутники и стража после падения не дерутся и не убегают
		const bool canReact = a_kind == Kind::kPerson && !a_target->IsPlayerTeammate() && !a_target->IsGuard();

		// уже лежит: толкаем без броска шанса, не чаще раза в секунду
		if (Actors::IsLyingRagdoll(a_target)) {
			auto& last = repushes[id];
			if (Settings::repush && (person || small) && a_now - last > 1s) {
				last = a_now;
				React::PushLying(a_player, a_target, canReact);
			}
			return;
		}

		if (a_inBrawl || a_target->IsInCombat() || !Actors::IsStanding(a_target) || React::IsBusy(a_target)) {
			return;
		}
		const bool seated = a_target->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal;
		if (seated && !Settings::seated) {
			return;
		}

		auto& next = nextSprint[id];
		if (a_now < next) {
			return;
		}
		next = a_now + std::chrono::seconds(Settings::cooldown.load());
		nextRun[id] = a_now + 1s;  // чтобы бег не сработал сразу вслед за спринтом

		// NPC выше уровнем и в тяжелой кирасе: падает сам игрок
		if (Settings::playerFall && a_kind == Kind::kPerson && !seated &&
			a_target->GetLevel() >= a_player->GetLevel() + Settings::levelDiff && IsWearingHeavy(a_target)) {
			React::PlayBump(a_target);
			React::Stagger(a_player, a_target);
			React::KnockdownPlayer(a_player, a_target);
			return;
		}

		const int chance = ChanceFor(a_target);
		const bool success = Roll(chance);
		if (Settings::debugLog) {
			SKSE::log::info("Bump {:08X}: chance {}%, success {}", id, chance, success);
		}
		if (!success) {
			return;
		}

		const bool heavy = !Settings::armorMode || IsWearingHeavy(a_player);
		if (seated && !(person && (heavy || Settings::seatedLight))) {
			return;  // из мебели шатание не проигрывается
		}

		// чтобы повторный толчок лежащего не сработал сразу вслед за первым
		repushes[id] = a_now + std::chrono::milliseconds(Settings::staggerDelay.load());

		React::PlayBump(a_target);
		React::SlowPlayer(a_player);

		if (small || seated || (person && !Settings::armorMode)) {
			React::Knockdown(a_player, a_target, canReact);
		} else if (person && heavy) {
			React::StaggerThenKnockdown(a_player, a_target, canReact);
		} else {
			React::Stagger(a_player, a_target);  // крупные животные и толчок без тяжелой брони
		}
	}

	// Обычный бег: только шатание, повторяется пока игрок напирает
	void RunHit(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind, Clock::time_point a_now)
	{
		const bool person = a_kind == Kind::kPerson || a_kind == Kind::kChild;
		if (!person && !IsSmallAnimal(a_target, a_kind)) {
			return;  // крупные животные на бег не реагируют
		}
		if (a_target->IsInCombat() || !Actors::IsStanding(a_target) || React::IsBusy(a_target) ||
			a_target->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
			return;
		}
		const auto id = a_target->GetFormID();
		auto& next = nextRun[id];
		if (a_now < next) {
			return;
		}
		next = a_now + std::chrono::milliseconds(Settings::runInterval.load());
		if (Settings::debugLog) {
			SKSE::log::info("Run bump {:08X}", id);
		}
		React::PlayBump(a_target);
		React::SlowPlayer(a_player);
		React::Stagger(a_player, a_target, static_cast<float>(Settings::runStrength.load()) / 100.0f);
	}

	void CheckContacts(RE::PlayerCharacter* a_player)
	{
		const auto now = Clock::now();
		TrackMovement(a_player, now);
		if (!Settings::enabled || !PlayerCanBump(a_player)) {
			return;
		}
		float yaw = a_player->data.angle.z;
		if (!PlayerIsMoving(a_player, yaw)) {
			return;  // стоит на месте
		}
		const bool sprinting = a_player->AsActorState()->IsSprinting();
		if (!sprinting && !Settings::runStagger) {
			return;
		}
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
		const float forwardX = std::sin(yaw);
		const float forwardY = std::cos(yaw);

		for (const auto& actorHandle : lists->highActorHandles) {
			const auto actor = actorHandle.get();
			const auto target = actor.get();
			if (!target || target == a_player || !target->Is3DLoaded()) {
				continue;
			}

			const bool lying = Actors::IsLyingRagdoll(target);
			const auto pos = lying ? BodyPosition(target) : target->GetPosition();
			const float dx = pos.x - origin.x;
			const float dy = pos.y - origin.y;
			const float distance = std::sqrt(dx * dx + dy * dy);
			// сначала дешевая проверка расстояния, потом ключевые слова
			if (distance > 260.0f || std::abs(pos.z - origin.z) > 100.0f) {
				continue;
			}
			// стоящий должен быть впереди, лежащий может быть и прямо под ногами
			const float facing = distance > 1.0f ? (dx * forwardX + dy * forwardY) / distance : 1.0f;
			if (facing < (lying ? -0.2f : 0.5f)) {
				continue;
			}
			if (target->IsDead() || target->IsGhost() || target->IsOnMount() || target->IsBeingRidden() ||
				(Settings::skipFollowers && target->IsPlayerTeammate())) {
				continue;
			}
			const auto kind = KindOf(target);
			if (!IsAllowed(kind) || distance > ReachFor(target, kind)) {
				continue;
			}

			// новый подход засчитывается только с разбега, стоя на месте никого не задеть
			auto& touch = touches[target->GetFormID()];
			if (now - lastFast > 400ms && now - touch > 300ms) {
				continue;
			}
			touch = now;

			if (sprinting) {
				Hit(a_player, target, kind, inCombat, now);
			} else if (!inCombat) {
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

	void OnSave() { React::RestoreSpeed(); }

	void Reset()
	{
		nextSprint.clear();
		nextRun.clear();
		touches.clear();
		repushes.clear();
		React::Reset();
	}
}
