#include "Menu.h"
#include "React.h"
#include "Settings.h"
#include "Sounds.h"

#include "SKSEMenuFramework.h"

namespace
{
	void Toggle(const char* a_label, std::atomic<int>& a_value)
	{
		bool value = a_value != 0;
		if (ImGuiMCP::Checkbox(a_label, &value)) {
			a_value = value ? 1 : 0;
			Settings::Save();
		}
	}

	void Slider(const char* a_label, std::atomic<int>& a_value, int a_min, int a_max, const char* a_format = "%d")
	{
		int value = a_value;
		if (ImGuiMCP::SliderInt(a_label, &value, a_min, a_max, a_format)) {
			a_value = std::clamp(value, a_min, a_max);  // Ctrl+клик позволяет ввести любое число
		}
		if (ImGuiMCP::IsItemDeactivatedAfterEdit()) {
			Settings::Save();
		}
	}

	void __stdcall RenderMain()
	{
		Toggle("Мод включен", Settings::enabled);
		Slider("Пауза для одной цели на спринте", Settings::cooldown, 1, 30, "%d сек");
		Slider("Повтор при обычном беге", Settings::runCooldown, 1, 10, "%d сек");
		Toggle("Шатание от обычного бега", Settings::runStagger);
		Toggle("Толкать уже лежащих", Settings::repush);

		ImGuiMCP::SeparatorText("Замедление игрока при столкновении");
		Toggle("Замедлять", Settings::slow);
		Slider("Насколько", Settings::slowPercent, 5, 60, "%d%%");
		Slider("Длительность", Settings::slowMs, 100, 1500, "%d мс");

		Toggle("Писать в лог", Settings::debugLog);
	}

	void __stdcall RenderNpc()
	{
		Slider("Дистанция столкновения##npc", Settings::radiusNpc, 40, 160);
		Slider("Сила PushActorAway##npc", Settings::forceNpc, 1, 10);
		Slider("Импульс по лежащему##npc", Settings::lyingImpulseNpc, 10, 1000);
		Toggle("Сидящие, спящие, занятые делом", Settings::seated);
		Toggle("Дети", Settings::children);
		Toggle("Не ронять спутников", Settings::skipFollowers);

		ImGuiMCP::SeparatorText("Обычный бег");
		Slider("Шанс шатания##runnpc", Settings::runChanceNpc, 0, 100, "%d%%");
		Slider("Сила шатания##runnpc", Settings::runStrengthNpc, 0, 100, "%d%%");

		ImGuiMCP::SeparatorText("Спринт: шатание");
		Slider("Шанс шатания##sprintnpc", Settings::sprintChanceNpc, 0, 100, "%d%%");
		Slider("Сила шатания##sprintnpc", Settings::sprintStrengthNpc, 0, 100, "%d%%");

		ImGuiMCP::SeparatorText("Спринт в тяжелой броне: шанс сбить с ног");
		Slider("Трусливые##chance", Settings::chanceCowardly, 0, 100, "%d%%");
		Slider("Обычные##chance", Settings::chanceNormal, 0, 100, "%d%%");
		Slider("Смелые и сильные##chance", Settings::chanceStrong, 0, 100, "%d%%");
		Slider("Сильный с уровня", Settings::strongLevel, 1, 100);
		Slider("Шатание перед падением", Settings::staggerDelay, 0, 1500, "%d мс");

		ImGuiMCP::SeparatorText("Оба в тяжелой броне: падают оба");
		Toggle("Включено##clash", Settings::levelClash);
		Slider("NPC выше вас на столько уровней", Settings::levelDiff, 0, 50);

		ImGuiMCP::SeparatorText("Тряска камеры (NPC)");
		Toggle("Включено##shake", Settings::playerShake);
		Slider("Сила при беге##shake", Settings::shakeRun, 0, 100, "%d%%");
		Slider("Сила на спринте##shake", Settings::shakeSprint, 0, 100, "%d%%");
		Slider("Длительность##shake", Settings::shakeMs, 50, 1000, "%d мс");

		ImGuiMCP::SeparatorText("Покачивание плеч и рук игрока");
		Toggle("Включено##sway", Settings::sway);
		Slider("Сила при беге##sway", Settings::swayRun, 0, 100, "%d%%");
		Slider("Сила на спринте##sway", Settings::swaySprint, 0, 100, "%d%%");
		Slider("Длительность##sway", Settings::swayMs, 150, 1200, "%d мс");
	}

	void __stdcall RenderCreatures()
	{
		Slider("Дистанция столкновения##cr", Settings::radiusCreature, 30, 160);
		Slider("Добавка за размер крупных", Settings::largeSize, 0, 200, "%d%%");
		Slider("Сила PushActorAway##cr", Settings::forceCreature, 1, 10);
		Slider("Импульс по лежащему##cr", Settings::lyingImpulseCreature, 10, 1000);

		ImGuiMCP::SeparatorText("Мелкие животные");
		Toggle("Курицы, лисы, зайцы, козы и т.п.", Settings::smallAnimals);
		Toggle("Собаки", Settings::dogs);
		Toggle("Курица падает и от обычного бега", Settings::chickenRunFall);
		Toggle("Остальные мелкие тоже падают от бега", Settings::smallRunFall);
		Slider("Шанс уронить на спринте", Settings::chanceCreature, 0, 100, "%d%%");

		ImGuiMCP::SeparatorText("Шатание мелких");
		Slider("Шанс при беге##cr", Settings::runChanceCreature, 0, 100, "%d%%");
		Slider("Сила при беге##cr", Settings::runStrengthCreature, 0, 100, "%d%%");
		Slider("Шанс на спринте##cr", Settings::sprintChanceCreature, 0, 100, "%d%%");
		Slider("Сила на спринте##cr", Settings::sprintStrengthCreature, 0, 100, "%d%%");

		ImGuiMCP::SeparatorText("Тряска камеры (существа)");
		Toggle("Включено##crshake", Settings::creatureShake);
		Slider("Сила при беге##crshake", Settings::shakeRunCreature, 0, 100, "%d%%");
		Slider("Сила на спринте##crshake", Settings::shakeSprintCreature, 0, 100, "%d%%");
		Slider("Длительность##crshake", Settings::shakeMsCreature, 50, 1000, "%d мс");

		ImGuiMCP::SeparatorText("Крупные (шатается только игрок)");
		Toggle("Коровы", Settings::cows);
		Toggle("Лошади", Settings::horses);
		Toggle("Остальные крупные", Settings::largeCreatures);
		Slider("Дракон", Settings::pushDragon, 0, 100, "%d%%");
		Slider("Великан", Settings::pushGiant, 0, 100, "%d%%");
		Slider("Мамонт", Settings::pushMammoth, 0, 100, "%d%%");
		Slider("Хоркер", Settings::pushHorker, 0, 100, "%d%%");
		Slider("Медведь, тролль, саблезуб", Settings::pushBeast, 0, 100, "%d%%");
		Slider("Корова", Settings::pushCow, 0, 100, "%d%%");
		Slider("Лошадь", Settings::pushHorse, 0, 100, "%d%%");
		Slider("Прочие", Settings::pushOther, 0, 100, "%d%%");
	}

	void SoundRow(const char* a_title, Sounds::Group a_group, bool a_ragdoll, std::atomic<int>& a_preset,
		std::atomic<int>& a_volume)
	{
		ImGuiMCP::SeparatorText(a_title);
		ImGuiMCP::PushID(a_title);
		Slider("Игровой звук", a_preset, 0, 2);
		Slider("Громкость", a_volume, 0, 100, "%d%%");
		if (ImGuiMCP::Button("Проверить")) {
			if (const auto player = RE::PlayerCharacter::GetSingleton()) {
				React::PlayImpact(player, a_group, a_ragdoll);
			}
		}
		ImGuiMCP::PopID();
	}

	void __stdcall RenderSounds()
	{
		using Sounds::Group;
		Toggle("Звуки включены", Settings::sound);
		Toggle("Использовать свои WAV-файлы, если они есть", Settings::customSounds);
		ImGuiMCP::Text("Папка: Data/SKSE/Plugins/SprintBump/Sounds");
		ImGuiMCP::Text("Имена: npc_stagger, npc_ragdoll, small_stagger, small_ragdoll, large_stagger");
		if (ImGuiMCP::Button("Перечитать папку")) {
			Sounds::Reload();
		}
		ImGuiMCP::Text("Игровой звук: 0 - кулак, 1 - булава, 2 - молот");

		SoundRow("NPC: шатание", Group::kNpc, false, Settings::npcStaggerSound, Settings::npcStaggerVolume);
		SoundRow("NPC: падение", Group::kNpc, true, Settings::npcRagdollSound, Settings::npcRagdollVolume);
		SoundRow("Мелкие: шатание", Group::kSmall, false, Settings::smallStaggerSound, Settings::smallStaggerVolume);
		SoundRow("Мелкие: падение", Group::kSmall, true, Settings::smallRagdollSound, Settings::smallRagdollVolume);
		SoundRow("Крупные: удар", Group::kLarge, false, Settings::largeStaggerSound, Settings::largeStaggerVolume);
	}

	void __stdcall RenderReactions()
	{
		Toggle("NPC реагируют после падения", Settings::reactions);

		ImGuiMCP::SeparatorText("Реплика после вставания");
		Toggle("Встав, сразу говорят реплику", Settings::getUpLine);

		ImGuiMCP::SeparatorText("Шанс полезть в драку");
		Slider("Трусливые##fight", Settings::fightCowardly, 0, 100, "%d%%");
		Slider("Обычные##fight", Settings::fightNormal, 0, 100, "%d%%");
		Slider("Смельчаки##fight", Settings::fightBrave, 0, 100, "%d%%");

		ImGuiMCP::SeparatorText("Если не дерется");
		Toggle("Трусливый убегает", Settings::fleeCowardly);
		Toggle("Обычный убегает", Settings::fleeNormal);
	}
}

namespace Menu
{
	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled()) {
			SKSE::log::warn("SKSE Menu Framework not found, using INI settings only");
			return;
		}
		SKSEMenuFramework::SetSection("Sprint Bump");
		SKSEMenuFramework::AddSectionItem("Общее", RenderMain);
		SKSEMenuFramework::AddSectionItem("NPC", RenderNpc);
		SKSEMenuFramework::AddSectionItem("Существа", RenderCreatures);
		SKSEMenuFramework::AddSectionItem("Звуки", RenderSounds);
		SKSEMenuFramework::AddSectionItem("После падения", RenderReactions);
		SKSE::log::info("Menu registered");
	}
}
