#include "React.h"
#include "Actors.h"
#include "Bump.h"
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
		bool              armed{ false };    // игрок достал оружие: кулаки больше не навязываем
		bool              vanilla{ false };  // драку ведет игровой квест DGIntimidateQuest
		bool              checked{ false };  // убедились, что квест запустился
		std::vector<std::pair<RE::TESForm*, bool>> taken{};  // снятое оружие (форма, левая рука)
	};

	std::vector<Pending> falls;      // ждут падения после шатания
	std::vector<Pending> reactions;  // ждут, пока NPC встанет
	std::vector<Brawl>   brawls;
	std::vector<Pending> lines;      // встали и сейчас скажут реплику
	std::vector<Pending> decisions;  // после реплики решают: драться или бежать

	constexpr std::size_t kMaxBrawls = 1;  // дуэль один на один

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

	// Убирает из рук NPC оружие и запрещает доставать его снова до конца драки.
	// Из инвентаря ничего не удаляется.
	void Disarm(RE::Actor* a_actor, Brawl& a_brawl)
	{
		for (const bool left : { false, true }) {
			const auto form = a_actor->GetEquippedObject(left);
			if (!IsRealWeapon(form)) {
				continue;
			}
			if (form->As<RE::TESObjectWEAP>()) {
				Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "UnequipItem",
					form, true, true);  // abPreventEquip, abSilent
			} else if (const auto spell = form->As<RE::SpellItem>()) {
				Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "UnequipSpell",
					spell, static_cast<std::int32_t>(left ? 0 : 1));
			}
			const std::pair<RE::TESForm*, bool> entry{ form, left };
			if (std::ranges::find(a_brawl.taken, entry) == a_brawl.taken.end()) {
				a_brawl.taken.push_back(entry);
			}
		}
	}

	void Rearm(RE::Actor* a_actor, const Brawl& a_brawl)
	{
		for (const auto& [form, left] : a_brawl.taken) {
			if (form->As<RE::TESObjectWEAP>()) {
				Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "EquipItem", form, false, true);
			} else if (const auto spell = form->As<RE::SpellItem>()) {
				Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "EquipSpell",
					spell, static_cast<std::int32_t>(left ? 0 : 1));
			}
		}
	}

	RE::TESQuest* FindQuest(std::string_view a_editorID)
	{
		const auto data = RE::TESDataHandler::GetSingleton();
		if (!data) {
			return nullptr;
		}
		for (const auto quest : data->GetFormArray<RE::TESQuest>()) {
			const char* id = quest ? quest->GetFormEditorID() : nullptr;
			if (id && a_editorID == id) {
				return quest;
			}
		}
		return nullptr;
	}

	RE::TESQuest* BrawlQuest()
	{
		static RE::TESQuest* quest = FindQuest("DGIntimidateQuest"sv);
		return quest;
	}

	// Ванильный кулачный бой: то же, что делает реплика вызова на драку
	bool StartVanillaBrawl(RE::Actor* a_actor)
	{
		static RE::TESQuest* favor = FindQuest("DialogueFavorGeneric"sv);
		const auto quest = BrawlQuest();
		if (!favor || !quest || quest->IsRunning()) {
			SKSE::log::warn("Vanilla brawl unavailable: favor {}, quest {}", favor != nullptr, quest != nullptr);
			return false;
		}
		return Actors::Call(static_cast<RE::TESForm*>(favor), RE::FormType::Quest,
			"FavorDialogueScript", "Brawl", a_actor);
	}

	// Запасной вариант: обычный бой, но NPC остается без оружия
	bool StartFistFight(RE::PlayerCharacter* a_player, Brawl& a_brawl, RE::Actor* a_actor)
	{
		a_brawl.vanilla = false;
		Disarm(a_actor, a_brawl);
		return Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "StartCombat",
			static_cast<RE::Actor*>(a_player));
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
			Brawl brawl{ a_actor->GetHandle(), Clock::now() };
			brawl.vanilla = Settings::vanillaBrawl && StartVanillaBrawl(a_actor);
			if (brawl.vanilla || StartFistFight(a_player, brawl, a_actor)) {
				const auto text = std::string(a_actor->GetDisplayFullName()) + " вызывает вас на кулачный бой!";
				RE::DebugNotification(text.c_str());
				SKSE::log::info("Brawl requested {:08X}, vanilla {}", a_actor->GetFormID(), brawl.vanilla);
				brawls.push_back(std::move(brawl));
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
			Bump::Pause(actor->GetFormID());  // пауза считается с момента, когда NPC встал

			// реплики и реакции есть только у людей
			if (!actor->IsChild() && !actor->HasKeywordString("ActorTypeNPC"sv)) {
				return true;
			}
			const auto delay = std::chrono::milliseconds(Settings::lineDelay.load());
			if (Settings::getUpLine && Roll(Settings::lineChance)) {
				lines.push_back({ a_pending.actor, a_now + delay, false });
			}
			if (a_pending.canReact && Settings::reactions) {
				decisions.push_back({ a_pending.actor, a_now + delay + 1800ms, true });  // дать договорить
			}
			return true;
		});
	}

	void UpdateDecisions(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		std::erase_if(decisions, [&](const Pending& a_pending) {
			if (a_now < a_pending.time) {
				return false;
			}
			const auto actor = a_pending.actor.get();
			const bool realFight = a_player->IsInCombat() && !React::IsOnlyBrawl(a_player);
			if (!IsGone(actor.get()) && Actors::IsStanding(actor.get()) && !actor->IsInCombat() && !realFight &&
				!a_player->IsDead() && actor->GetPosition().GetDistance(a_player->GetPosition()) < 1500.0f) {
				React_(a_player, actor.get());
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
			// за время паузы NPC могли снова уронить
			if (!IsGone(actor.get()) && Actors::IsStanding(actor.get()) && !a_player->IsDead()) {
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
			if (a_brawl.vanilla) {
				const auto quest = BrawlQuest();
				const bool running = quest && quest->IsRunning();
				if (a_brawl.checked) {
					return !running;  // правила и конец драки - на стороне игры
				}
				if (age < 3s) {
					return false;
				}
				a_brawl.checked = true;
				if (running) {
					SKSE::log::info("Vanilla brawl running {:08X}", actor->GetFormID());
					return false;
				}
				// квест не принял этого NPC (например, неподходящий голос)
				SKSE::log::warn("Vanilla brawl did not start {:08X}, using fist fight", actor->GetFormID());
				a_brawl.start = a_now;
				return !StartFistFight(a_player, a_brawl, actor.get());
			}
			if (!a_brawl.armed && PlayerIsArmed(a_player)) {
				a_brawl.armed = true;  // дальше это обычный бой по правилам игры
			}
			if (a_brawl.armed) {
				if (actor->IsInCombat()) {
					return false;
				}
				Rearm(actor.get(), a_brawl);
				return true;
			}
			// драка заканчивается до того, как кто-то умрет
			if (a_player->IsDead() || HealthRatio(actor.get()) < 0.25f || HealthRatio(a_player) < 0.25f ||
				age > 60s || actor->GetPosition().GetDistance(a_player->GetPosition()) > 2000.0f) {
				Calm(actor.get());
				Rearm(actor.get(), a_brawl);
				return true;
			}
			if (age > 5s && !actor->IsInCombat()) {
				Rearm(actor.get(), a_brawl);
				return true;
			}
			Disarm(actor.get(), a_brawl);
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
		const bool built = audio->BuildSoundDataFromDescriptor(handle, impact->sound1);
		auto position = a_target->GetPosition();
		position.z += 80.0f;
		handle.SetPosition(position);
		if (const auto root = a_target->Get3D()) {
			handle.SetObjectToFollow(root);
		}
		handle.SetVolume(static_cast<float>(Settings::soundVolume.load()) / 100.0f);
		const bool played = handle.Play();
		if (Settings::debugLog) {
			SKSE::log::info("Sound {:08X}: descriptor {:08X}, built {}, played {}", a_target->GetFormID(),
				impact->sound1->GetFormID(), built, played);
		}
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
		// ждем, пока встанет: пауза, реплика, реакция
		if (pushed && !Contains(reactions, a_target)) {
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

	void SayLater(RE::Actor* a_actor)
	{
		if (Settings::getUpLine && Roll(Settings::lineChance)) {
			lines.push_back({ a_actor->GetHandle(), Clock::now() + std::chrono::milliseconds(Settings::lineDelay.load()), false });
		}
	}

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
		UpdateDecisions(a_player, now);
		UpdateBrawls(a_player, now);
	}

	void Reset()
	{
		falls.clear();
		reactions.clear();
		brawls.clear();
		lines.clear();
		decisions.clear();
	}
}
