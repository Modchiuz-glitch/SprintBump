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

	// Когда игрок в последний раз касался NPC: шанс бросается один раз за столкновение
	std::unordered_map<RE::FormID, Clock::time_point> contacts;
	// То же самое для обычного бега, чтобы он не мешал спринту
	std::unordered_map<RE::FormID, Clock::time_point> runContacts;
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
			return Settings::creatures && Settings::dogs;
		case Kind::kCow:
			return Settings::creatures && Settings::cows;
		case Kind::kHorse:
			return Settings::creatures && Settings::horses;
		case Kind::kCreature:
			return Settings::creatures && Settings::otherCreatures;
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

	// Обычный бег: не шаг и клавиша (стик) движения нажата.
	// a_yaw получает направление движения.
	bool PlayerIsRunning(RE::PlayerCharacter* a_player, float& a_yaw)
	{
		const auto controls = RE::PlayerControls::GetSingleton();
		if (!controls || a_player->AsActorState()->IsWalking()) {
			return false;
		}
		const auto input = controls->data.moveInputVec;
		if (input.x * input.x + input.y * input.y < 0.36f) {
			return false;  // стоит или чуть наклоняет стик
		}
		// от первого лица и с оружием в руках персонаж может бежать боком и назад
		const auto camera = RE::PlayerCamera::GetSingleton();
		if ((camera && camera->IsInFirstPerson()) || a_player->AsActorState()->IsWeaponDrawn()) {
			a_yaw += std::atan2(input.x, input.y);
		}
		return true;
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

	void Hit(RE::PlayerCharacter* a_player, RE::Actor* a_target, Kind a_kind, bool a_inBrawl, Clock::time_point a_now)
	{
		const auto id = a_target->GetFormID();

		// уже лежит: толкаем без броска шанса, не чаще раза в секунду
		if (Actors::IsLyingRagdoll(a_target)) {
			auto& last = repushes[id];
			if (Settings::repush && a_now - last > 1s) {
				last = a_now;
				contacts[id] = a_now;
				React::PlayBump(a_target);
				Actors::Push(a_player, a_target, static_cast<float>(Settings::force.load()));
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

		auto& lastContact = contacts[id];
		const bool newContact = a_now - lastContact > std::chrono::seconds(Settings::cooldown.load());
		lastContact = a_now;
		if (!newContact) {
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

		// чтобы повторный толчок лежащего не сработал сразу вслед за первым
		repushes[id] = a_now + std::chrono::milliseconds(Settings::staggerDelay.load());

		// дети, животные, спутники и стража после падения просто встают
		const bool canReact = a_kind == Kind::kPerson && !a_target->IsPlayerTeammate() && !a_target->IsGuard();
		const bool heavy = !Settings::armorMode || IsWearingHeavy(a_player);

		if (!seated || heavy || Settings::seatedLight) {
			React::PlayBump(a_target);
		}

		if (seated) {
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

	// Обычный бег: только шатание, без падения
	void RunHit(RE::PlayerCharacter* a_player, RE::Actor* a_target, Clock::time_point a_now)
	{
		if (a_target->IsInCombat() || !Actors::IsStanding(a_target) || React::IsBusy(a_target) ||
			a_target->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
			return;
		}
		const auto id = a_target->GetFormID();
		const auto pause = std::chrono::seconds(Settings::cooldown.load());

		// только что был толчок на спринте
		if (const auto it = contacts.find(id); it != contacts.end() && a_now - it->second <= pause) {
			return;
		}

		auto& lastContact = runContacts[id];
		const bool newContact = a_now - lastContact > pause;
		lastContact = a_now;
		if (!newContact || !Roll(Settings::runChance)) {
			return;
		}
		if (Settings::debugLog) {
			SKSE::log::info("Run bump {:08X}", id);
		}
		React::PlayBump(a_target);
		React::Stagger(a_player, a_target, static_cast<float>(Settings::runStrength.load()) / 100.0f);
	}

	void CheckContacts(RE::PlayerCharacter* a_player)
	{
		if (!Settings::enabled || !PlayerCanBump(a_player)) {
			return;
		}
		float yaw = a_player->data.angle.z;
		const bool sprinting = a_player->AsActorState()->IsSprinting();
		if (!sprinting && (!Settings::runStagger || !PlayerIsRunning(a_player, yaw))) {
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
		const auto now = Clock::now();

		for (const auto& actorHandle : lists->highActorHandles) {
			const auto actor = actorHandle.get();
			const auto target = actor.get();
			if (!target || target == a_player || !target->Is3DLoaded()) {
				continue;
			}

			const auto pos = target->GetPosition();
			const float dx = pos.x - origin.x;
			const float dy = pos.y - origin.y;
			const float distance = std::sqrt(dx * dx + dy * dy);
			// сначала дешевая проверка расстояния, потом ключевые слова
			if (distance > 260.0f || distance < 1.0f || std::abs(pos.z - origin.z) > 100.0f) {
				continue;
			}
			if ((dx * forwardX + dy * forwardY) / distance < 0.5f) {
				continue;  // не впереди
			}
			if (target->IsDead() || target->IsGhost() || target->IsOnMount() || target->IsBeingRidden() ||
				(Settings::skipFollowers && target->IsPlayerTeammate())) {
				continue;
			}
			const auto kind = KindOf(target);
			if (!IsAllowed(kind) || distance > ReachFor(target, kind)) {
				continue;
			}
			if (sprinting) {
				Hit(a_player, target, kind, inCombat, now);
			} else if (!inCombat) {
				RunHit(a_player, target, now);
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
		contacts.clear();
		runContacts.clear();
		repushes.clear();
		React::Reset();
	}
}
