#include "React.h"
#include "Actors.h"
#include "Bump.h"
#include "Settings.h"

namespace
{
	using Clock = std::chrono::steady_clock;
	using Subtype = RE::DIALOGUE_DATA::Subtype;

	struct Pending
	{
		RE::ActorHandle   actor;
		Clock::time_point time;
		bool              canReact;
	};

	// Отложенное шатание того, кого пришлось поднять из мебели
	struct Wobble
	{
		RE::ActorHandle   actor;
		Clock::time_point time;
		float             magnitude;
		bool              done{ false };  // пошатнулся, осталось вернуть к занятию
	};

	// Одновременно только одна дуэль
	struct Duel
	{
		RE::ActorHandle   actor;
		Clock::time_point start;
		bool              checked{ false };  // убедились, что квест запустился
	};

	std::vector<Pending> falls;      // ждут падения после шатания
	std::vector<Pending> reactions;  // ждут, пока NPC встанет
	std::vector<Pending> duels;      // договорят и вызовут на дуэль
	std::vector<Pending> yields;     // убегают и сейчас попросят пощады
	std::vector<Wobble>  wobbles;
	std::optional<Duel>  duel;

	std::mt19937& Rng()
	{
		static std::mt19937 rng{ std::random_device{}() };
		return rng;
	}

	bool Roll(int a_percent)
	{
		return std::uniform_int_distribution<int>{ 1, 100 }(Rng()) <= a_percent;
	}

	bool IsGone(RE::Actor* a_actor)
	{
		return !a_actor || !a_actor->Is3DLoaded() || a_actor->IsDead();
	}

	bool IsPerson(RE::Actor* a_actor)
	{
		return a_actor->IsChild() || a_actor->HasKeywordString("ActorTypeNPC"sv);
	}

	// Тема из Skyrim.esm с наибольшим числом реплик
	RE::TESTopic* FindTopic(Subtype a_subtype)
	{
		const auto& [forms, lock] = RE::TESForm::GetAllForms();
		const RE::BSReadLockGuard guard{ lock.get() };
		if (!forms) {
			return nullptr;
		}
		RE::TESTopic* best = nullptr;
		for (const auto& [id, form] : *forms) {
			const auto candidate = form ? form->As<RE::TESTopic>() : nullptr;
			if (!candidate || id >= 0x01000000 || candidate->data.subtype.get() != a_subtype) {
				continue;
			}
			if (!best || candidate->numTopicInfos > best->numTopicInfos) {
				best = candidate;
			}
		}
		return best;
	}

	// ObjectReference.Say: голос и условия выбирает сама игра
	void Say(RE::Actor* a_actor, RE::TESTopic* a_topic)
	{
		if (!a_topic) {
			return;
		}
		const bool said = Actors::Call(a_actor, RE::FormType::ActorCharacter, "Actor", "Say",
			a_topic, static_cast<RE::Actor*>(nullptr), false);
		if (Settings::debugLog) {
			SKSE::log::info("Line {:08X}: topic {:08X}, {}", a_actor->GetFormID(), a_topic->GetFormID(), said);
		}
	}

	// "Смотри куда идешь!"
	void SayBumpLine(RE::Actor* a_actor)
	{
		static RE::TESTopic* topic = FindTopic(Subtype::kActorCollidewithActor);
		Say(a_actor, topic);
	}

	// Убегающий просит пощады. Ванильная реплика зависит от голоса NPC,
	// поэтому текст дублируется сообщением на экране.
	void SayYieldLine(RE::Actor* a_actor)
	{
		static RE::TESTopic* topic = FindTopic(Subtype::kBleedout);
		Say(a_actor, topic);
		const auto text = std::string(a_actor->GetDisplayFullName()) +
		                  (Roll(50) ? ": Хватит, не надо!" : ": Мне с тобой не справиться!");
		RE::DebugNotification(text.c_str());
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

	// Стадии 10-14 квеста DGIntimidateQuest означают идущий кулачный бой
	bool BrawlStageActive()
	{
		const auto quest = BrawlQuest();
		if (!quest || !quest->IsRunning()) {
			return false;
		}
		const auto stage = quest->GetCurrentStageID();
		return stage >= 10 && stage <= 14;
	}

	void LogBrawlQuest(const char* a_when)
	{
		if (const auto quest = BrawlQuest()) {
			SKSE::log::info("Brawl quest {}: running {}, stage {}", a_when, quest->IsRunning(),
				quest->GetCurrentStageID());
		}
	}

	// Вызывает на кулачный бой так же, как это делает реплика в диалоге
	bool StartDuel(RE::Actor* a_actor)
	{
		static RE::TESQuest* favor = FindQuest("DialogueFavorGeneric"sv);
		if (duel || BrawlStageActive()) {
			return false;
		}
		if (!favor || !BrawlQuest()) {
			SKSE::log::warn("Brawl quests not found: favor {}, brawl {}", favor != nullptr, BrawlQuest() != nullptr);
			return false;
		}
		LogBrawlQuest("before");
		const bool sent = Actors::Call(static_cast<RE::TESForm*>(favor), RE::FormType::Quest,
			"FavorDialogueScript", "Brawl", a_actor);
		SKSE::log::info("Brawl call {:08X}: {}", a_actor->GetFormID(), sent);
		if (sent) {
			duel = Duel{ a_actor->GetHandle(), Clock::now() };
		}
		return sent;
	}

	bool IsFighting(RE::Actor* a_actor, RE::Actor* a_player)
	{
		return a_actor->IsInCombat() && a_actor->GetActorRuntimeData().currentCombatTarget.get().get() == a_player;
	}

	void UpdateDuel(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		if (!duel) {
			return;
		}
		const auto actor = duel->actor.get();
		const auto age = a_now - duel->start;
		if (IsGone(actor.get()) || a_player->IsDead()) {
			duel.reset();
			return;
		}
		if (age < 3s) {
			return;
		}
		const bool active = BrawlStageActive() || IsFighting(actor.get(), a_player);
		if (!duel->checked) {
			duel->checked = true;
			LogBrawlQuest("after");
			if (active) {
				const auto text = std::string(actor->GetDisplayFullName()) + " вызывает вас на кулачный бой!";
				RE::DebugNotification(text.c_str());
			} else {
				SKSE::log::warn("Brawl did not start for {:08X}", actor->GetFormID());
				duel.reset();
			}
		} else if (!active) {
			duel.reset();  // бой окончен
		}
	}

	// Встал: реплика сразу, потом дуэль или бегство
	void GetUp(RE::PlayerCharacter* a_player, const Pending& a_pending, RE::Actor* a_actor, Clock::time_point a_now)
	{
		const bool isClose = a_actor->GetPosition().GetDistance(a_player->GetPosition()) < 1500.0f;
		if (a_pending.canReact && Settings::reactions && isClose && !a_actor->IsInCombat() &&
			!a_player->IsInCombat()) {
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

			if (Roll(fight)) {
				if (!duel && duels.empty()) {
					duels.push_back({ a_pending.actor, a_now + 1800ms, true });  // дать договорить
				}
			} else if (flee) {
				a_actor->InitiateFlee(a_player, true, true, false, nullptr, nullptr, 1000.0f, 2000.0f);
				SKSE::log::info("Flee {:08X}", a_actor->GetFormID());
				if (Settings::getUpLine) {
					yields.push_back({ a_pending.actor, a_now + 200ms, false });
				}
				return;
			}
		}
		if (Settings::getUpLine) {
			SayBumpLine(a_actor);
		}
	}

	void UpdateReactions(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		std::erase_if(reactions, [&](const Pending& a_pending) {
			const auto actor = a_pending.actor.get();
			const auto age = a_now - a_pending.time;
			if (IsGone(actor.get()) || age > 60s || a_player->IsDead()) {
				return true;
			}
			if (age < 1s || !Actors::IsStanding(actor.get())) {
				return false;  // еще лежит
			}
			Bump::Pause(actor->GetFormID());  // пауза считается с момента, когда NPC встал
			if (IsPerson(actor.get())) {
				GetUp(a_player, a_pending, actor.get(), a_now);
			}
			return true;
		});
	}

	void UpdateQueued(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		std::erase_if(yields, [&](const Pending& a_pending) {
			if (a_now < a_pending.time) {
				return false;
			}
			const auto actor = a_pending.actor.get();
			if (!IsGone(actor.get())) {
				SayYieldLine(actor.get());
			}
			return true;
		});
		std::erase_if(duels, [&](const Pending& a_pending) {
			if (a_now < a_pending.time) {
				return false;
			}
			const auto actor = a_pending.actor.get();
			if (!IsGone(actor.get()) && Actors::IsStanding(actor.get()) && !actor->IsInCombat() &&
				!a_player->IsInCombat() && !a_player->IsDead() &&
				actor->GetPosition().GetDistance(a_player->GetPosition()) < 1500.0f) {
				StartDuel(actor.get());
			}
			return true;
		});
	}

	bool PlayStagger(RE::Actor* a_from, RE::Actor* a_target, float a_magnitude)
	{
		constexpr float kTwoPi = 6.2831853f;
		const auto from = a_from->GetPosition();
		const auto to = a_target->GetPosition();
		float direction = (std::atan2(from.x - to.x, from.y - to.y) - a_target->data.angle.z) / kTwoPi;
		direction -= std::floor(direction);

		a_target->SetGraphVariableFloat("staggerDirection", direction);
		a_target->SetGraphVariableFloat("staggerMagnitude", a_magnitude);
		return a_target->NotifyAnimationGraph("staggerStart");
	}

	void UpdateWobbles(RE::PlayerCharacter* a_player, Clock::time_point a_now)
	{
		std::erase_if(wobbles, [&](Wobble& a_wobble) {
			if (a_now < a_wobble.time) {
				return false;
			}
			const auto actor = a_wobble.actor.get();
			if (IsGone(actor.get()) || !Actors::IsStanding(actor.get()) || actor->IsInCombat()) {
				return true;
			}
			if (!a_wobble.done) {
				const bool ok = PlayStagger(a_player, actor.get(), a_wobble.magnitude);
				if (Settings::debugLog) {
					SKSE::log::info("Stagger from furniture {:08X}: {}", actor->GetFormID(), ok);
				}
				a_wobble.done = true;
				a_wobble.time = a_now + 2s;
				return false;
			}
			Actors::Call(actor.get(), RE::FormType::ActorCharacter, "Actor", "EvaluatePackage");
			return true;
		});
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

	bool Contains(const std::vector<Pending>& a_list, RE::Actor* a_actor)
	{
		return std::ranges::any_of(a_list, [&](const Pending& a_pending) {
			return a_pending.actor.get().get() == a_actor;
		});
	}

	// Звуки берутся из ванильных ударов по телу этой расы
	constexpr RE::FormID kImpactWeapons[] = {
		0x000001F4,  // кулак
		0x00013982,  // железная булава
		0x00013981   // железный боевой молот
	};
}

namespace React
{
	void PlayImpact(RE::Actor* a_target, bool a_ragdoll)
	{
		const auto kind = Actors::KindOf(a_target);
		const auto group = Actors::IsPerson(kind) ? Sounds::Group::kNpc :
		                   Actors::IsLarge(kind)  ? Sounds::Group::kLarge :
		                                            Sounds::Group::kSmall;
		PlayImpact(a_target, group, a_ragdoll);
	}

	void PlayImpact(RE::Actor* a_target, Sounds::Group a_group, bool a_ragdoll)
	{
		int volume = 0;
		int preset = 0;
		switch (a_group) {
		case Sounds::Group::kNpc:
			volume = a_ragdoll ? Settings::npcRagdollVolume.load() : Settings::npcStaggerVolume.load();
			preset = a_ragdoll ? Settings::npcRagdollSound.load() : Settings::npcStaggerSound.load();
			break;
		case Sounds::Group::kSmall:
			volume = a_ragdoll ? Settings::smallRagdollVolume.load() : Settings::smallStaggerVolume.load();
			preset = a_ragdoll ? Settings::smallRagdollSound.load() : Settings::smallStaggerSound.load();
			break;
		case Sounds::Group::kLarge:  // крупные не падают
			volume = Settings::largeStaggerVolume.load();
			preset = Settings::largeStaggerSound.load();
			a_ragdoll = false;
			break;
		}
		if (!Settings::sound || volume == 0) {
			return;
		}
		// свой WAV-файл, если он есть, заменяет игровой звук
		if (Settings::customSounds && Sounds::Play(a_group, a_ragdoll, static_cast<float>(volume) / 100.0f)) {
			return;
		}
		const auto weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kImpactWeapons[preset]);
		const auto race = a_target->GetRace();
		const auto audio = RE::BSAudioManager::GetSingleton();
		const auto set = weapon ? weapon->impactDataSet : nullptr;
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
		handle.SetVolume(static_cast<float>(volume) / 100.0f);
		const bool played = handle.Play();
		if (Settings::debugLog) {
			SKSE::log::info("Sound {:08X}: {} descriptor {:08X}, built {}, played {}", a_target->GetFormID(),
				a_ragdoll ? "ragdoll" : "stagger", impact->sound1->GetFormID(), built, played);
		}
	}

	void Stagger(RE::PlayerCharacter* a_player, RE::Actor* a_target, float a_magnitude)
	{
		PlayImpact(a_target, false);
		const bool seated = a_target->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal;
		if (!seated && PlayStagger(a_player, a_target, a_magnitude)) {
			return;
		}
		// сидит, спит или занят анимацией, из которой шатание не проигрывается
		a_target->NotifyAnimationGraph("IdleForceDefaultState");
		wobbles.push_back({ a_target->GetHandle(), Clock::now() + 200ms, a_magnitude });
	}

	void StaggerPlayer(RE::PlayerCharacter* a_player, RE::Actor* a_from, float a_magnitude)
	{
		PlayImpact(a_from, false);
		const bool ok = PlayStagger(a_from, a_player, a_magnitude);
		if (Settings::debugLog) {
			SKSE::log::info("Player stagger from {:08X}: strength {}, {}", a_from->GetFormID(), a_magnitude, ok);
		}
	}

	// Game.ShakeCamera(player, strength, duration)
	void ShakePlayer(RE::PlayerCharacter* a_player, bool a_creature, bool a_sprint)
	{
		const bool on = a_creature ? Settings::creatureShake != 0 : Settings::playerShake != 0;
		const int percent = a_creature ?
		                        (a_sprint ? Settings::shakeSprintCreature.load() : Settings::shakeRunCreature.load()) :
		                        (a_sprint ? Settings::shakeSprint.load() : Settings::shakeRun.load());
		const int ms = a_creature ? Settings::shakeMsCreature.load() : Settings::shakeMs.load();
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!on || percent == 0 || !vm) {
			return;
		}
		auto args = RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(a_player),
			static_cast<float>(percent) / 100.0f, static_cast<float>(ms) / 1000.0f);
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
		vm->DispatchStaticCall("Game", "ShakeCamera", args, callback);
	}

	void Knockdown(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact)
	{
		PlayImpact(a_target, true);
		const int force = Actors::IsPerson(Actors::KindOf(a_target)) ? Settings::forceNpc.load() :
		                                                                Settings::forceCreature.load();
		const bool pushed = Actors::Push(a_player, a_target, static_cast<float>(force));
		if (Settings::debugLog) {
			SKSE::log::info("Knockdown {:08X}: {}", a_target->GetFormID(), pushed);
		}
		// ждем, пока встанет: пауза, реплика, реакция
		if (pushed && !Contains(reactions, a_target)) {
			reactions.push_back({ a_target->GetHandle(), Clock::now(), a_canReact });
		}
	}

	void StaggerThenKnockdown(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact, float a_magnitude)
	{
		const auto delay = std::chrono::milliseconds(Settings::staggerDelay.load());
		if (delay.count() == 0) {
			Knockdown(a_player, a_target, a_canReact);
			return;
		}
		Stagger(a_player, a_target, a_magnitude);
		falls.push_back({ a_target->GetHandle(), Clock::now() + delay, a_canReact });
	}

	bool IsBusy(RE::Actor* a_target)
	{
		// уже падает или как раз вызывает на бой: повторный толчок срывал дуэль
		return Contains(falls, a_target) || Contains(duels, a_target) ||
		       (duel && !duel->checked && duel->actor.get().get() == a_target);
	}

	bool IsOnlyBrawl(RE::PlayerCharacter* a_player)
	{
		if (!duel) {
			return false;
		}
		const auto lists = RE::ProcessLists::GetSingleton();
		if (!lists) {
			return false;
		}
		for (const auto& handle : lists->highActorHandles) {
			const auto actor = handle.get();
			if (actor && IsFighting(actor.get(), a_player) && duel->actor.get().get() != actor.get()) {
				return false;  // есть настоящий враг
			}
		}
		return true;
	}

	void Update(RE::PlayerCharacter* a_player)
	{
		const auto now = Clock::now();
		UpdateFalls(a_player, now);
		UpdateWobbles(a_player, now);
		UpdateReactions(a_player, now);
		UpdateQueued(a_player, now);
		UpdateDuel(a_player, now);
	}

	void Reset()
	{
		falls.clear();
		reactions.clear();
		duels.clear();
		yields.clear();
		wobbles.clear();
		duel.reset();
	}
}
