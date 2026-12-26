#include "Settings.h"

namespace
{
	constexpr auto kPath = "Data/SKSE/Plugins/SprintBump.ini";

	void Read(const std::unordered_map<std::string, int>& a_map, const char* a_key, std::atomic<int>& a_out, int a_min, int a_max)
	{
		if (const auto it = a_map.find(a_key); it != a_map.end()) {
			a_out = std::clamp(it->second, a_min, a_max);
		}
	}

	void Read(const std::unordered_map<std::string, int>& a_map, const char* a_key, std::atomic<bool>& a_out)
	{
		if (const auto it = a_map.find(a_key); it != a_map.end()) {
			a_out = it->second != 0;
		}
	}
}

namespace Settings
{
	void Load()
	{
		std::ifstream file(kPath);
		std::unordered_map<std::string, int> values;
		std::string line;

		while (std::getline(file, line)) {
			const auto pos = line.find('=');
			if (pos == std::string::npos) {
				continue;
			}
			try {
				values[line.substr(0, pos)] = std::stoi(line.substr(pos + 1));
			} catch (const std::exception&) {
				SKSE::log::warn("Bad INI line: {}", line);
			}
		}

		Read(values, "Enabled", enabled);
		Read(values, "SkipFollowers", skipFollowers);
		Read(values, "DebugLog", debugLog);
		Read(values, "Force", force, 1, 100);
		Read(values, "ChanceCowardly", chanceCowardly, 0, 100);
		Read(values, "ChanceNormal", chanceNormal, 0, 100);
		Read(values, "ChanceStrong", chanceStrong, 0, 100);
		Read(values, "StrongLevel", strongLevel, 1, 100);
		Read(values, "Radius", radius, 40, 160);
		Read(values, "Cooldown", cooldown, 1, 30);
	}

	void Save()
	{
		std::ofstream file(kPath, std::ios::trunc);
		if (!file) {
			SKSE::log::error("Cannot write {}", kPath);
			return;
		}

		file << "[General]\n"
		     << "Enabled=" << (enabled ? 1 : 0) << '\n'
		     << "SkipFollowers=" << (skipFollowers ? 1 : 0) << '\n'
		     << "DebugLog=" << (debugLog ? 1 : 0) << '\n'
		     << "Force=" << force.load() << '\n'
		     << "ChanceCowardly=" << chanceCowardly.load() << '\n'
		     << "ChanceNormal=" << chanceNormal.load() << '\n'
		     << "ChanceStrong=" << chanceStrong.load() << '\n'
		     << "StrongLevel=" << strongLevel.load() << '\n'
		     << "Radius=" << radius.load() << '\n'
		     << "Cooldown=" << cooldown.load() << '\n';
	}
}
