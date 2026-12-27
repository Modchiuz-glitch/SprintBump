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

	struct Line
	{
		RE::ActorHandle   actor;
		Clock::time_point time;
		Clock::time_point created;
		RE::NiPoint3      origin;
		bool              reacted;  // ему велели драться или убегать
	};
	std::vector<Line> lines;  // встали и сейчас, возможно, скажут реплику

	float             slowAmount = 0.0f;  // на сколько сейчас снижен SpeedMult
	Clock::time_point slowUntil{};

	bool Roll(int a_percent)
	{
		static std::mt19937 rng{ std::random_device{}() };
		return std::uniform_int_distribution<int>{ 1, 100 }(rng) <= a_percent;
	}

	bool IsGone(RE::Actor* a_actor)
	{
		return !a_actor || !a_actor->Is3DLoaded() || a_actor->IsDead();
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

	// Настоящая кулачная драка из игры: DialogueFavorGeneric.Brawl() через
	// Story Manager запускает квест DGIntimidateQuest. Он один, поэтому
	// одновременно возможна только одна драка.
	bool StartBrawl(RE::Actor* a_actor)
	{
		const auto favor = RE::TESForm::LookupByEditorID<RE::TESQuest>("DialogueFavorGeneric");
		const auto brawl = RE::TESForm::LookupByEditorID<RE::TESQuest>("DGIntimidateQuest");
		if (!favor || !brawl) {
			SKSE::log::warn("Brawl quests not found: favor {}, brawl {}", favor != nullptr, brawl != nullptr);
			return false;
		}
		if (brawl->IsRunning()) {
			SKSE::log::info("Brawl quest is busy, stage {}", brawl->GetCurrentStageID());
			return false;
		}
		const bool sent = Actors::Call(favor, RE::FormType::Quest, "FavorDialogueScript", "Brawl",
			a_actor, static_cast<RE::Actor*>(nullptr));
		SKSE::log::info("Brawl {:08X}: {}", a_actor->GetFormID(), sent);
		return sent;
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
				if (!candidate || candidate->data.subtype.get() != RE::DIALOGUE_DATA::Subtype::kActorCollidewithActor) {
					continue;
				}
				SKSE::log::info("Bump topic candidate {:08X}: {} infos", id, candidate->numTopicInfos);
				if (id < 0x01000000 && (!best || candidate->numTopicInfos > best->numTopicInfos)) {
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
			const auto base = a_actor->GetActorBase();
			const auto voice = base ? base->voiceType : nullptr;
			SKSE::log::info("Get up line {:08X}: {}, voice {:08X}", a_actor->GetFormID(), said,
				voice ? voice->GetFormID() : 0);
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

		if (brawls.empty() && Roll(fight)) {
			if (StartBrawl(a_actor)) {
				brawls.push_back({ a_actor->GetHandle(), Clock::now() });
				return true;
			}
		}
		if (flee) {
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
			if (actor->IsInCombat()) {
				return true;
			}
			const bool reacted = a_pending.canReact && Settings::reactions && isClose && !realFight &&
			                     React_(a_player, actor.get());
			if (Settings::getUpLine && Roll(Settings::lineChance)) {
				// тому, кому велели драться или убегать, даем 3 секунды и проверяем, послушался ли
				const auto pause = reacted ? std::chrono::milliseconds(3000) :
				                             std::chrono::milliseconds(Settings::lineDelay.load());
				lines.push_back({ a_pending.actor, a_now + pause, a_now, actor->GetPosition(), reacted });
			}
			return true;
		});
	}

	void UpdateLines(Clock::time_point a_now)
	{
		std::erase_if(lines, [&](const Line& a_line) {
			const auto actor = a_line.actor.get();
			if (IsGone(actor.get()) || a_now - a_line.created > 20s) {
				return true;
			}
			if (a_now < a_line.time || !Actors::IsStanding(actor.get())) {
				return false;
			}
			const bool fled = a_line.reacted && actor->GetPosition().GetDistance(a_line.origin) > 200.0f;
			if (!actor->IsInCombat() && !fled) {
				SayBumpLine(actor.get());
			}
			return true;
		});
	}

	// Заставляет игру пересчитать скорость после изменения SpeedMult
	void RefreshSpeed(RE::PlayerCharacter* a_player)
	{
		const auto values = a_player->AsActorValueOwner();
		values->ModActorValue(RE::ActorValue::kCarryWeight, 0.1f);
		values->ModActorValue(RE::ActorValue::kCarryWeight, -0.1f);
	}

	// Запоминает упавшего, чтобы после вставания он отреагировал
	void Queue(RE::Actor* a_target, bool a_canReact)
	{
		// реплики есть только у людей, в том числе у детей, стражи и спутников
		const bool canTalk = a_target->IsChild() || a_target->HasKeywordString("ActorTypeNPC"sv);
		if (!canTalk || (!Settings::reactions && !Settings::getUpLine)) {
			return;
		}
		std::erase_if(lines, [&](const Line& a_line) { return a_line.actor.get().get() == a_target; });
		for (auto& pending : reactions) {
			if (pending.actor.get().get() == a_target) {
				pending.time = Clock::now();
				return;
			}
		}
		reactions.push_back({ a_target->GetHandle(), Clock::now(), a_canReact });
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
			// исход драки решает сама игра, мы только следим, идет ли она
			return age > 5s && !actor->IsInCombat();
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
	// Звук берется из ванильного удара кулаком. Набор ударов без оружия
	// записан у расы, у самого "оружия" Unarmed его может не быть.
	void PlayBump(RE::Actor* a_target)
	{
		if (!Settings::sound || Settings::soundVolume == 0) {
			return;
		}
		const auto player = RE::PlayerCharacter::GetSingleton();
		const auto audio = RE::BSAudioManager::GetSingleton();
		const auto race = a_target->GetRace();
		if (!player || !audio || !race) {
			return;
		}
		const auto playerRace = player->GetRace();
		const auto unarmed = RE::TESForm::LookupByID<RE::TESObjectWEAP>(0x1F4);

		RE::BGSSoundDescriptorForm* sound = nullptr;
		for (const auto set : { playerRace ? playerRace->impactDataSet : nullptr, race->impactDataSet,
				 unarmed ? unarmed->impactDataSet : nullptr }) {
			if (!set) {
				continue;
			}
			if (const auto it = set->impactMap.find(race->bloodImpactMaterial);
				it != set->impactMap.end() && it->second) {
				sound = it->second->sound1;
			}
			for (const auto& [material, impact] : set->impactMap) {
				if (!sound && impact) {
					sound = impact->sound1;
				}
			}
			if (sound) {
				break;
			}
		}
		if (!sound) {
			SKSE::log::warn("No impact sound for {:08X}", a_target->GetFormID());
			return;
		}

		RE::BSSoundHandle handle;
		audio->BuildSoundDataFromDescriptor(handle, sound);
		handle.SetPosition(a_target->GetPosition());
		handle.SetObjectToFollow(a_target->Get3D());
		handle.SetVolume(static_cast<float>(Settings::soundVolume.load()) / 100.0f);
		const bool played = handle.Play();
		if (Settings::debugLog) {
			SKSE::log::info("Sound {:08X}: valid {}, played {}", sound->GetFormID(), handle.IsValid(), played);
		}
	}

	// PushActorAway на уже лежащего не действует, поэтому бьем по телу импульсом
	void PushLying(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact)
	{
		const float yaw = a_player->data.angle.z;
		const bool pushed = Actors::Call(a_target, RE::FormType::ActorCharacter, "Actor", "ApplyHavokImpulse",
			std::sin(yaw), std::cos(yaw), 0.4f, static_cast<float>(Settings::repushForce.load()));
		if (Settings::debugLog) {
			SKSE::log::info("Push lying {:08X}: {}", a_target->GetFormID(), pushed);
		}
		PlayBump(a_target);
		Queue(a_target, a_canReact);
	}

	// npc.PushActorAway(player, force)
	void KnockdownPlayer(RE::PlayerCharacter* a_player, RE::Actor* a_by)
	{
		const bool pushed = Actors::Call(a_by, RE::FormType::ActorCharacter, "Actor", "PushActorAway",
			static_cast<RE::Actor*>(a_player), static_cast<float>(Settings::force.load()));
		if (Settings::debugLog) {
			SKSE::log::info("Player knocked down by {:08X}: {}", a_by->GetFormID(), pushed);
		}
	}

	void SlowPlayer(RE::PlayerCharacter* a_player)
	{
		if (!Settings::slow) {
			return;
		}
		slowUntil = Clock::now() + std::chrono::milliseconds(Settings::slowTime.load());
		if (slowAmount > 0.0f) {
			return;  // уже замедлен: только продлеваем, не складываем
		}
		slowAmount = static_cast<float>(Settings::slowPercent.load());
		a_player->AsActorValueOwner()->RestoreActorValue(
			RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kSpeedMult, -slowAmount);
		RefreshSpeed(a_player);
	}

	void RestoreSpeed()
	{
		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player || slowAmount <= 0.0f) {
			return;
		}
		player->AsActorValueOwner()->RestoreActorValue(
			RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kSpeedMult, slowAmount);
		RefreshSpeed(player);
		slowAmount = 0.0f;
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
		if (pushed) {
			Queue(a_target, a_canReact);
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
		UpdateLines(now);
		if (slowAmount > 0.0f && now >= slowUntil) {
			RestoreSpeed();
		}
		UpdateBrawls(a_player, now);
	}

	void Reset()
	{
		RestoreSpeed();
		falls.clear();
		reactions.clear();
		brawls.clear();
		lines.clear();
	}
}
