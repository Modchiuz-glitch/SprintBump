#include "React.h"
#include "Actors.h"
#include "Settings.h"

namespace
{
	using Clock = std::chrono::steady_clock;

	struct Pending
	{
		RE::ActorHandle   actor;
		Clock::time_point time;
		bool              canReact;
	};

	struct Brawl
	{
		RE::ActorHandle   actor;
		Clock::time_point start;
		bool              armed{ false };  // игрок достал оружие: кулаки больше не навязываем
	};

	std::vector<Pending> falls;      // ждут падения после шатания
	std::vector<Pending> reactions;  // ждут, пока NPC встанет
	std::vector<Brawl>   brawls;
	std::vector<Pending> lines;      // встали и сейчас скажут реплику

	constexpr std::size_t kMaxBrawls = 3;

	bool Roll(int a_percent)
	{
		static std::mt19937 rng{ std::random_device{}() };
		return std::uniform_int_distribution<int>{ 1, 100 }(rng) <= a_percent;
	}

	bool IsGone(RE::Actor* a_actor)
	{
		return !a_actor || !a_actor->Is3DLoaded() || a_actor->IsDead();
	}

	float HealthRatio(RE::Actor* a_actor)
	{
		const auto values = a_actor->AsActorValueOwner();
		const float max = values->GetPermanentActorValue(RE::ActorValue::kHealth);
		return max > 0.0f ? values->GetActorValue(RE::ActorValue::kHealth) / max : 1.0f;
	}

	bool IsRealWeapon(RE::TESForm* a_form)
	{
		if (!a_form) {
			return false;
		}
		if (const auto weapon = a_form->As<RE::TESObjectWEAP>()) {
			return !weapon->IsHandToHandMelee();
		}
		return a_form->Is(RE::FormType::Spell);
	}

	bool PlayerIsArmed(RE::PlayerCharacter* a_player)
	{
		return a_player->AsActorState()->IsWeaponDrawn() &&
		       (IsRealWeapon(a_player->GetEquippedObject(false)) || IsRealWeapon(a_player->GetEquippedObject(true)));
	}

	// Убирает из рук NPC оружие и заклинания. Из инвентаря ничего не удаляется.
	void Disarm(RE::Actor* a_actor)
	{
		const auto equip = RE::ActorEquipManager::GetSingleton();
		for (const bool left : { false, true }) {
			const auto form = a_actor->GetEquippedObject(left);
			if (!IsRealWeapon(form)) {
				continue;
			}
			if (const auto weapon = form->As<RE::TESObjectWEAP>()) {
				if (equip) {
					equip->UnequipObject(a_actor, weapon);
				}
			} else if (const auto spell = form->As<RE::SpellItem>()) {
				Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "UnequipSpell",
					spell, static_cast<std::int32_t>(left ? 0 : 1));
			}
		}
	}

	void Calm(RE::Actor* a_actor)
	{
		a_actor->StopCombat();
		Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "StopCombatAlarm");
	}

	// Ванильная тема "в меня врезались" ("Смотри куда идешь!").
	// Берем тему из Skyrim.esm с наибольшим числом реплик.
	RE::TESTopic* BumpTopic()
	{
		static RE::TESTopic* topic = []() -> RE::TESTopic* {
			const auto& [forms, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard guard{ lock.get() };
			if (!forms) {
				return nullptr;
			}
			RE::TESTopic* best = nullptr;
			for (const auto& [id, form] : *forms) {
				const auto candidate = form ? form->As<RE::TESTopic>() : nullptr;
				if (!candidate || id >= 0x01000000 ||
					candidate->data.subtype.get() != RE::DIALOGUE_DATA::Subtype::kActorCollidewithActor) {
					continue;
				}
				if (!best || candidate->numTopicInfos > best->numTopicInfos) {
					best = candidate;
				}
			}
			SKSE::log::info("Bump topic: {:08X}", best ? best->GetFormID() : 0);
			return best;
		}();
		return topic;
	}

	// ObjectReference.Say(topic, None, false): голос и условия выбирает сама игра
	void SayBumpLine(RE::Actor* a_actor)
	{
		const auto topic = BumpTopic();
		if (!topic) {
			return;
		}
		const bool said = Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "Say",
			topic, static_cast<RE::Actor*>(nullptr), false);
		if (Settings::debugLog) {
			SKSE::log::info("Get up line {:08X}: {}", a_actor->GetFormID(), said);
		}
	}

	// true, если NPC полез в драку или убегает
	bool React_(RE::PlayerCharacter* a_player, RE::Actor* a_actor)
	{
		const auto temper = Actors::TemperOf(a_actor, Settings::strongLevel);
		int fight = Settings::fightNormal;
		bool flee = Settings::fleeNormal != 0;
		if (temper == Actors::Temper::kCowardly) {
			fight = Settings::fightCowardly;
			flee = Settings::fleeCowardly != 0;
		} else if (temper == Actors::Temper::kBrave) {
			fight = Settings::fightBrave;
			flee = false;
		}

		if (brawls.size() < kMaxBrawls && Roll(fight)) {
			Disarm(a_actor);
			if (Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "StartCombat",
					static_cast<RE::Actor*>(a_player))) {
				brawls.push_back({ a_actor->GetHandle(), Clock::now() });
				SKSE::log::info("Brawl started {:08X}", a_actor->GetFormID());
			}
			return true;
		} else if (flee) {
			a_actor->InitiateFlee(a_player, true, true, false, nullptr, nullptr, 1000.0f, 2000.0f);
			SKSE::log::info("Flee {:08X}", a_actor->GetFormID());
			return true;
		}
		return false;
	}

	void UpdateFalls(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		std::erase_if(falls, [&](const Pending& a_pending) {
			if (a_now < a_pending.time) {
				return false;
			}
			const auto actor = a_pending.actor.get();
			if (!IsGone(actor.get()) && Actors::IsStanding(actor.get())) {
				React::Knockdown(a_player, actor.get(), a_pending.canReact);
			}
			return true;
		});
	}

	void UpdateReactions(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		std::erase_if(reactions, [&](const Pending& a_pending) {
			const auto actor = a_pending.actor.get();
			const auto age = a_now - a_pending.time;
			if (IsGone(actor.get()) || age > 30s || a_player->IsDead()) {
				return true;
			}
			if (age < 1s || !Actors::IsStanding(actor.get())) {
				return false;  // еще лежит
			}
			const bool isClose = actor->GetPosition().GetDistance(a_player->GetPosition()) < 1500.0f;
			const bool realFight = a_player->IsInCombat() && !React::IsOnlyBrawl(a_player);
			if (isClose && !actor->IsInCombat() && !realFight) {
				const bool busy = a_pending.canReact && Settings::reactions && React_(a_player, actor.get());
				if (!busy && Settings::getUpLine && Roll(Settings::lineChance)) {
					lines.push_back({ a_pending.actor, a_now + std::chrono::milliseconds(Settings::lineDelay.load()), false });
				}
			}
			return true;
		});
	}

	void UpdateLines(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		std::erase_if(lines, [&](const Pending& a_pending) {
			if (a_now < a_pending.time) {
				return false;
			}
			const auto actor = a_pending.actor.get();
			// за время паузы NPC могли снова уронить или начался бой
			if (!IsGone(actor.get()) && Actors::IsStanding(actor.get()) && !actor->IsInCombat() &&
				!a_player->IsDead()) {
				SayBumpLine(actor.get());
			}
			return true;
		});
	}

	void UpdateBrawls(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		static Clock::time_point last{};
		if (a_now - last < 200ms) {
			return;
		}
		last = a_now;

		std::erase_if(brawls, [&](Brawl& a_brawl) {
			const auto actor = a_brawl.actor.get();
			if (IsGone(actor.get())) {
				return true;
			}
			const auto age = a_now - a_brawl.start;
			if (!a_brawl.armed && PlayerIsArmed(a_player)) {
				a_brawl.armed = true;  // дальше это обычный бой по правилам игры
			}
			if (a_brawl.armed) {
				return !actor->IsInCombat();
			}
			// драка заканчивается до того, как кто-то умрет
			if (a_player->IsDead() || HealthRatio(actor.get()) < 0.25f || HealthRatio(a_player) < 0.25f ||
				age > 60s || actor->GetPosition().GetDistance(a_player->GetPosition()) > 2000.0f) {
				Calm(actor.get());
				return true;
			}
			if (age > 5s && !actor->IsInCombat()) {
				return true;
			}
			Disarm(actor.get());
			return false;
		});
	}

	bool Contains(const std::vector<Pending>& a_list, RE::Actor* a_actor)
	{
		return std::ranges::any_of(a_list, [&](const Pending& a_pending) {
			return a_pending.actor.get().get() == a_actor;
		});
	}
}

namespace React
{
	// Звук берется из ванильного удара кулаком по телу этой расы
	void PlayBump(RE::Actor* a_target)
	{
		if (!Settings::sound || Settings::soundVolume == 0) {
			return;
		}
		const auto unarmed = RE::TESForm::LookupByID<RE::TESObjectWEAP>(0x1F4);
		const auto race = a_target->GetRace();
		const auto audio = RE::BSAudioManager::GetSingleton();
		const auto set = unarmed ? unarmed->impactDataSet : nullptr;
		if (!set || !race || !audio) {
			return;
		}

		RE::BGSImpactData* impact = nullptr;
		if (const auto it = set->impactMap.find(race->bloodImpactMaterial); it != set->impactMap.end()) {
			impact = it->second;
		} else if (set->impactMap.begin() != set->impactMap.end()) {
			impact = set->impactMap.begin()->second;
		}
		if (!impact || !impact->sound1) {
			if (Settings::debugLog) {
				SKSE::log::warn("No impact sound for {:08X}", a_target->GetFormID());
			}
			return;
		}

		RE::BSSoundHandle handle;
		audio->BuildSoundDataFromDescriptor(handle, impact->sound1);
		auto position = a_target->GetPosition();
		position.z += 80.0f;
		handle.SetPosition(position);
		handle.SetVolume(static_cast<float>(Settings::soundVolume.load()) / 100.0f);
		handle.Play();
	}

	// Обычное игровое шатание
	void Stagger(RE::PlayerCharacter* a_player, RE::Actor* a_target, float a_magnitude)
	{
		constexpr float kTwoPi = 6.2831853f;
		const auto from = a_player->GetPosition();
		const auto to = a_target->GetPosition();
		float direction = (std::atan2(from.x - to.x, from.y - to.y) - a_target->data.angle.z) / kTwoPi;
		direction -= std::floor(direction);

		a_target->SetGraphVariableFloat("staggerDirection", direction);
		a_target->SetGraphVariableFloat("staggerMagnitude", a_magnitude);
		a_target->NotifyAnimationGraph("staggerStart");
	}

	void Knockdown(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact)
	{
		const bool pushed = Actors::Push(a_player, a_target, static_cast<float>(Settings::force.load()));
		if (Settings::debugLog) {
			SKSE::log::info("Knockdown {:08X}: {}", a_target->GetFormID(), pushed);
		}
		// реплики есть только у людей, в том числе у детей, стражи и спутников
		const bool canTalk = a_target->IsChild() || a_target->HasKeywordString("ActorTypeNPC"sv);
		if (pushed && canTalk && (Settings::reactions || Settings::getUpLine) && !Contains(reactions, a_target)) {
			reactions.push_back({ a_target->GetHandle(), Clock::now(), a_canReact });
		}
	}

	void StaggerThenKnockdown(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact)
	{
		const auto delay = std::chrono::milliseconds(Settings::staggerDelay.load());
		if (delay.count() == 0) {
			Knockdown(a_player, a_target, a_canReact);
			return;
		}
		Stagger(a_player, a_target);
		falls.push_back({ a_target->GetHandle(), Clock::now() + delay, a_canReact });
	}

	bool IsBusy(RE::Actor* a_target) { return Contains(falls, a_target); }

	bool IsOnlyBrawl(RE::PlayerCharacter* a_player)
	{
		if (brawls.empty() || std::ranges::any_of(brawls, [](const Brawl& a_brawl) { return a_brawl.armed; })) {
			return false;
		}
		const auto lists = RE::ProcessLists::GetSingleton();
		if (!lists) {
			return false;
		}
		for (const auto& handle : lists->highActorHandles) {
			const auto actor = handle.get();
			if (!actor || !actor->IsInCombat() ||
				actor->GetActorRuntimeData().currentCombatTarget.get().get() != a_player) {
				continue;
			}
			const bool ours = std::ranges::any_of(brawls, [&](const Brawl& a_brawl) {
				return a_brawl.actor.get().get() == actor.get();
			});
			if (!ours) {
				return false;  // есть настоящий враг
			}
		}
		return true;
	}

	void Update(RE::PlayerCharacter* a_player)
	{
		const auto now = Clock::now();
		UpdateFalls(a_player, now);
		UpdateReactions(a_player, now);
		UpdateLines(a_player, now);
		UpdateBrawls(a_player, now);
	}

	void Reset()
	{
		falls.clear();
		reactions.clear();
		brawls.clear();
		lines.clear();
	}
}
