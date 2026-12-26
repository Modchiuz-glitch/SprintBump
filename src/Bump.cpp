#include "Bump.h"
#include "Settings.h"

namespace
{
	using Clock = std::chrono::steady_clock;

	// Когда в последний раз игрок касался конкретного NPC. Нужна, чтобы шанс
	// бросался один раз за столкновение, а не каждый кадр.
	std::unordered_map<RE::FormID, Clock::time_point> contacts;

	bool IsStanding(RE::Actor* a_actor)
	{
		const auto state = a_actor->AsActorState();
		return state->GetKnockState() == RE::KNOCK_STATE_ENUM::kNormal &&
		       !state->IsSwimming() &&
		       !a_actor->IsInRagdollState() &&
		       !a_actor->IsOnMount() &&
		       !a_actor->IsInKillMove();
	}

	bool PlayerCanBump(RE::PlayerCharacter* a_player)
	{
		const auto ui = RE::UI::GetSingleton();
		if (!ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) {
			return false;  // меню или диалог
		}
		const auto state = a_player->AsActorState();
		return state->IsSprinting() &&
		       !state->IsSneaking() &&
		       !a_player->IsInCombat() &&
		       !a_player->IsDead() &&
		       IsStanding(a_player);
	}

	bool IsValidTarget(RE::PlayerCharacter* a_player, RE::Actor* a_target)
	{
		if (!a_target || a_target == a_player || !a_target->Is3DLoaded()) {
			return false;
		}
		if (!a_target->HasKeywordString("ActorTypeNPC"sv)) {
			return false;  // только люди, эльфы и т.п.
		}
		if (a_target->IsDead() || a_target->IsChild() || a_target->IsGhost() || a_target->IsInCombat()) {
			return false;
		}
		if (Settings::skipFollowers && a_target->IsPlayerTeammate()) {
			return false;
		}
		// сидящих и лежащих не трогаем: ragdoll из мебели ломает анимации
		return a_target->AsActorState()->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal &&
		       IsStanding(a_target);
	}

	int ChanceFor(RE::Actor* a_target)
	{
		const float confidence = a_target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kConfidence);
		if (confidence < 0.5f) {  // 0 = Cowardly
			return Settings::chanceCowardly;
		}
		if (a_target->GetLevel() >= Settings::strongLevel) {
			return Settings::chanceStrong;
		}
		return Settings::chanceNormal;
	}

	bool Roll(int a_percent)
	{
		static std::mt19937 rng{ std::random_device{}() };
		return std::uniform_int_distribution<int>{ 1, 100 }(rng) <= a_percent;
	}

	// Вызывает Papyrus: player.PushActorAway(target, force)
	bool PushActorAway(RE::PlayerCharacter* a_player, RE::Actor* a_target, float a_force)
	{
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) {
			return false;
		}
		const auto policy = vm->GetObjectHandlePolicy();
		const auto bindPolicy = vm->GetObjectBindPolicy();
		if (!policy || !bindPolicy) {
			return false;
		}

		const auto handle = policy->GetHandleForObject(
			static_cast<RE::VMTypeID>(RE::FormType::Reference),
			static_cast<RE::TESObjectREFR*>(a_player));
		if (handle == policy->EmptyHandle()) {
			return false;
		}

		RE::BSTSmartPointer<RE::BSScript::Object> object;
		if (!vm->FindBoundObject(handle, "ObjectReference", object)) {
			if (!vm->CreateObject("ObjectReference", object) || !object) {
				return false;
			}
			bindPolicy->BindObject(object, handle);
		}

		RE::Actor* target = a_target;
		auto args = RE::MakeFunctionArguments(std::move(target), std::move(a_force));
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
		return vm->DispatchMethodCall(object, "PushActorAway", args, callback);
	}

	void Update(RE::PlayerCharacter* a_player)
	{
		if (!Settings::enabled || !PlayerCanBump(a_player)) {
			return;
		}
		const auto lists = RE::ProcessLists::GetSingleton();
		if (!lists) {
			return;
		}

		const auto origin = a_player->GetPosition();
		const float yaw = a_player->data.angle.z;
		const float forwardX = std::sin(yaw);
		const float forwardY = std::cos(yaw);
		const auto now = Clock::now();
		const auto cooldown = std::chrono::seconds(Settings::cooldown.load());

		for (const auto& actorHandle : lists->highActorHandles) {
			const auto actor = actorHandle.get();
			const auto target = actor.get();
			if (!target) {
				continue;
			}

			const auto pos = target->GetPosition();
			const float dx = pos.x - origin.x;
			const float dy = pos.y - origin.y;
			const float distance = std::sqrt(dx * dx + dy * dy);
			const float reach = static_cast<float>(Settings::radius.load());

			// рядом, на той же высоте и впереди (конус 60 градусов в каждую сторону)
			if (distance > reach || distance < 1.0f || std::abs(pos.z - origin.z) > 100.0f) {
				continue;
			}
			if ((dx * forwardX + dy * forwardY) / distance < 0.5f) {
				continue;
			}
			if (!IsValidTarget(a_player, target)) {
				continue;
			}

			auto& lastContact = contacts[target->GetFormID()];
			const bool newContact = now - lastContact > cooldown;
			lastContact = now;
			if (!newContact) {
				continue;
			}

			const int chance = ChanceFor(target);
			const bool success = Roll(chance);
			const bool pushed = success && PushActorAway(a_player, target, static_cast<float>(Settings::force.load()));
			if (Settings::debugLog) {
				SKSE::log::info("Bump {:08X}: chance {}%, roll {}, pushed {}", target->GetFormID(), chance, success, pushed);
			}
		}
	}

	struct PlayerUpdateHook
	{
		static void thunk(RE::PlayerCharacter* a_player, float a_delta)
		{
			func(a_player, a_delta);
			Update(a_player);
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

	void Reset() { contacts.clear(); }
}
