#include "Menu.h"
#include "Settings.h"

#include "SKSEMenuFramework.h"

namespace
{
	void Toggle(const char* a_label, std::atomic<bool>& a_value)
	{
		bool value = a_value;
		if (ImGuiMCP::Checkbox(a_label, &value)) {
			a_value = value;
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

	void __stdcall Render()
	{
		Toggle("Мод включен", Settings::enabled);
		Toggle("Не ронять спутников", Settings::skipFollowers);

		ImGuiMCP::SeparatorText("Толчок");
		Slider("Сила PushActorAway", Settings::force, 1, 100);
		Slider("Дистанция столкновения", Settings::radius, 40, 160);
		Slider("Пауза для одного NPC", Settings::cooldown, 1, 30, "%d сек");

		ImGuiMCP::SeparatorText("Шанс падения");
		Slider("Трусливые", Settings::chanceCowardly, 0, 100, "%d%%");
		Slider("Обычные", Settings::chanceNormal, 0, 100, "%d%%");
		Slider("Сильные", Settings::chanceStrong, 0, 100, "%d%%");
		Slider("Сильный с уровня", Settings::strongLevel, 1, 100);

		ImGuiMCP::SeparatorText("Отладка");
		Toggle("Писать столкновения в лог", Settings::debugLog);
		ImGuiMCP::TextWrapped("%s", "В бою и во время диалога мод отключается сам.");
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
		SKSEMenuFramework::AddSectionItem("Настройки", Render);
	}
}
