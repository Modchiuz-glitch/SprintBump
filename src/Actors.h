#pragma once

// Общие проверки NPC и вызов Papyrus-функций
namespace Actors
{
	enum class Temper
	{
		kCowardly,
		kNormal,
		kBrave
	};

	inline Temper TemperOf(RE::Actor* a_actor, int a_strongLevel)
	{
		const float confidence = a_actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kConfidence);
		if (confidence < 0.5f) {  // 0 = Cowardly
			return Temper::kCowardly;
		}
		if (confidence >= 2.5f || a_actor->GetLevel() >= a_strongLevel) {  // 3 = Brave, 4 = Foolhardy
			return Temper::kBrave;
		}
		return Temper::kNormal;
	}

	inline bool IsStanding(RE::Actor* a_actor)
	{
		const auto state = a_actor->AsActorState();
		return state->GetKnockState() == RE::KNOCK_STATE_ENUM::kNormal &&
		       !state->IsSwimming() &&
		       !a_actor->IsInRagdollState() &&
		       !a_actor->IsOnMount() &&
		       !a_actor->IsInKillMove();
	}

	inline bool IsLyingRagdoll(RE::Actor* a_actor)
	{
		const auto knock = a_actor->AsActorState()->GetKnockState();
		if (knock == RE::KNOCK_STATE_ENUM::kGetUp) {
			return false;  // уже встает: не трогаем
		}
		// после PushActorAway лежащий часто остается в состоянии kQueued, поэтому смотрим и на ragdoll
		return a_actor->IsInRagdollState() ||
		       knock == RE::KNOCK_STATE_ENUM::kDown ||
		       knock == RE::KNOCK_STATE_ENUM::kOut ||
		       knock == RE::KNOCK_STATE_ENUM::kExplode;
	}

	inline bool IsWearingHeavy(RE::Actor* a_actor)
	{
		const auto armor = a_actor->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody);
		return armor && armor->IsHeavyArmor();
	}

	// Вызывает Papyrus-функцию a_function скрипта a_script на объекте a_ref
	template <class... Args>
	bool Call(RE::TESForm* a_ref, RE::FormType a_type, const char* a_script, const char* a_function, Args... a_args)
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
		const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(a_type), a_ref);
		if (handle == policy->EmptyHandle()) {
			return false;
		}

		RE::BSTSmartPointer<RE::BSScript::Object> object;
		if (!vm->FindBoundObject(handle, a_script, object)) {
			if (!vm->CreateObject(a_script, object) || !object) {
				return false;
			}
			bindPolicy->BindObject(object, handle);
		}

		auto args = RE::MakeFunctionArguments(std::move(a_args)...);
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
		return vm->DispatchMethodCall(object, a_function, args, callback);
	}

	// source.PushActorAway(target, force)
	inline bool Push(RE::Actor* a_source, RE::Actor* a_target, float a_force)
	{
		return Call(static_cast<RE::TESObjectREFR*>(a_source), RE::FormType::Reference,
			"ObjectReference", "PushActorAway", a_target, a_force);
	}

	// Толчок уже лежащего: PushActorAway на ragdoll не действует, нужен импульс Havok
	inline bool Impulse(RE::TESObjectREFR* a_target, float a_x, float a_y, float a_magnitude)
	{
		return Call(a_target, RE::FormType::Reference,
			"ObjectReference", "ApplyHavokImpulse", a_x, a_y, 0.35f, a_magnitude);
	}
}
