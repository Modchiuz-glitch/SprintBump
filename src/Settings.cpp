#include "Settings.h"

namespace
{
	constexpr auto kPath = "Data/SKSE/Plugins/SprintBump.ini";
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

#define READ(name, key, def, min, max)                      \
	if (const auto it = values.find(key); it != values.end()) { \
		name = std::clamp(it->second, min, max);            \
	}
		SETTINGS_LIST(READ)
#undef READ
	}

	void Save()
	{
		std::ofstream file(kPath, std::ios::trunc);
		if (!file) {
			SKSE::log::error("Cannot write {}", kPath);
			return;
		}

		file << "[General]\n";
#define WRITE(name, key, def, min, max) file << key << '=' << name.load() << '\n';
		SETTINGS_LIST(WRITE)
#undef WRITE
	}
}
