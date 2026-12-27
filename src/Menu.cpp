#include "Menu.h"
#include "React.h"
#include "Settings.h"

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
		Slider("Сила PushActorAway", Settings::force, 1, 100);
		Slider("Дистанция столкновения", Settings::radius, 40, 160);
		Slider("Пауза для одного NPC", Settings::cooldown, 1, 30, "%d сек");

		ImGuiMCP::SeparatorText("Обычный бег (без спринта)");
		Toggle("NPC шатаются от обычного бега", Settings::runStagger);
		Slider("Повтор шатания при беге", Settings::runCooldown, 1, 10, "%d сек");
		Slider("Шанс шатания##run", Settings::runChance, 0, 100, "%d%%");
		Slider("Сила шатания##run", Settings::runStrength, 0, 100, "%d%%");

		ImGuiMCP::SeparatorText("Звук столкновения");
		Toggle("Звук удара", Settings::sound);
		Slider("Громкость", Settings::soundVolume, 0, 100, "%d%%");
		if (ImGuiMCP::Button("Проверить звук")) {
			if (const auto player = RE::PlayerCharacter::GetSingleton()) {
				React::PlayBump(player);
			}
		}

		ImGuiMCP::SeparatorText("Замедление игрока при столкновении");
		Toggle("Замедлять", Settings::slow);
		Slider("Насколько", Settings::slowPercent, 5, 60, "%d%%");
		Slider("Длительность", Settings::slowMs, 100, 1500, "%d мс");

		ImGuiMCP::SeparatorText("Броня");
		Toggle("Зависит от брони игрока", Settings::armorMode);
		Slider("Тяжелая: шатание до падения", Settings::staggerDelay, 0, 1500, "%d мс");
		Toggle("Сидящих ронять и без тяжелой брони", Settings::seatedLight);
		Toggle("Врезался в тяжелую броню выше уровнем - падаешь", Settings::levelClash);

		ImGuiMCP::SeparatorText("Шанс сработать");
		Slider("Трусливые##chance", Settings::chanceCowardly, 0, 100, "%d%%");
		Slider("Обычные##chance", Settings::chanceNormal, 0, 100, "%d%%");
		Slider("Смелые и сильные##chance", Settings::chanceStrong, 0, 100, "%d%%");
		Slider("Сильный с уровня", Settings::strongLevel, 1, 100);

		Toggle("Писать в лог", Settings::debugLog);
	}

	void __stdcall RenderTargets()
	{
		Toggle("Сидящие, спящие, занятые делом", Settings::seated);
		Toggle("Дети", Settings::children);
		Toggle("Не ронять спутников", Settings::skipFollowers);
		Toggle("Толкать уже лежащих", Settings::repush);
		Slider("Импульс по лежащему", Settings::lyingImpulse, 10, 1000);

		ImGuiMCP::SeparatorText("Мелкие животные (падают)");
		Toggle("Курицы, лисы, зайцы, козы и т.п.", Settings::smallAnimals);
		Toggle("Собаки", Settings::dogs);

		ImGuiMCP::SeparatorText("Крупные (только шатаются на спринте)");
		Toggle("Коровы", Settings::cows);
		Toggle("Лошади", Settings::horses);
		Toggle("Остальные крупные", Settings::largeCreatures);
	}

	void __stdcall RenderReactions()
	{
		Toggle("NPC реагируют после падения", Settings::reactions);
		Toggle("Ванильный кулачный бой (brawl)", Settings::vanillaBrawl);

		ImGuiMCP::SeparatorText("Реплика после вставания");
		Toggle("Встав, говорят \"смотри куда идешь\"", Settings::getUpLine);
		Slider("Шанс реплики", Settings::lineChance, 0, 100, "%d%%");
		Slider("Пауза после вставания", Settings::lineDelay, 0, 3000, "%d мс");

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
		SKSEMenuFramework::AddSectionItem("Настройки", RenderMain);
		SKSEMenuFramework::AddSectionItem("Кого ронять", RenderTargets);
		SKSEMenuFramework::AddSectionItem("После падения", RenderReactions);
		SKSE::log::info("Menu registered");
	}
}
