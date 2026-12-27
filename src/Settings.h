#pragma once

// X(переменная, ключ в INI, значение по умолчанию, минимум, максимум)
#define SETTINGS_LIST(X)                              \
	X(enabled, "Enabled", 1, 0, 1)                    \
	X(debugLog, "DebugLog", 1, 0, 1)                  \
	X(force, "Force", 5, 1, 100)                      \
	X(radius, "Radius", 100, 40, 160)                 \
	X(cooldown, "Cooldown", 3, 1, 30)                 \
	/* кого ронять */                                 \
	X(skipFollowers, "SkipFollowers", 1, 0, 1)        \
	X(seated, "Seated", 1, 0, 1)                      \
	X(children, "Children", 1, 0, 1)                  \
	X(smallAnimals, "SmallAnimals", 1, 0, 1)          \
	X(dogs, "Dogs", 1, 0, 1)                          \
	X(cows, "Cows", 1, 0, 1)                          \
	X(horses, "Horses", 1, 0, 1)                      \
	X(largeCreatures, "LargeCreatures", 1, 0, 1)      \
	X(repush, "PushRagdolled", 1, 0, 1)               \
	X(lyingImpulse, "LyingImpulse", 150, 10, 1000)    \
	/* замедление игрока при столкновении */          \
	X(slow, "Slow", 1, 0, 1)                          \
	X(slowPercent, "SlowPercent", 30, 5, 60)          \
	X(slowMs, "SlowMs", 500, 100, 1500)               \
	/* уровень + тяжелая броня */                     \
	X(levelClash, "LevelClash", 1, 0, 1)              \
	/* броня */                                       \
	X(armorMode, "ArmorMode", 1, 0, 1)                \
	X(staggerDelay, "StaggerDelayMs", 400, 0, 1500)   \
	X(seatedLight, "SeatedFallWithoutHeavy", 1, 0, 1) \
	/* обычный бег */                                 \
	X(runStagger, "RunStagger", 1, 0, 1)              \
	X(runChance, "RunStaggerChance", 100, 0, 100)     \
	X(runStrength, "RunStaggerStrength", 25, 0, 100)  \
	X(runCooldown, "RunCooldown", 1, 1, 10)           \
	/* реплика после падения */                       \
	X(getUpLine, "GetUpLine", 1, 0, 1)                \
	X(lineChance, "GetUpLineChance", 100, 0, 100)     \
	X(lineDelay, "GetUpLineDelayMs", 500, 0, 3000)    \
	/* звук столкновения */                           \
	X(sound, "Sound", 1, 0, 1)                        \
	X(soundVolume, "SoundVolume", 80, 0, 100)         \
	/* шансы */                                       \
	X(chanceCowardly, "ChanceCowardly", 100, 0, 100)  \
	X(chanceNormal, "ChanceNormal", 65, 0, 100)       \
	X(chanceStrong, "ChanceStrong", 90, 0, 100)       \
	X(strongLevel, "StrongLevel", 25, 1, 100)         \
	/* после падения */                               \
	X(reactions, "Reactions", 1, 0, 1)                \
	X(vanillaBrawl, "VanillaBrawl", 1, 0, 1)          \
	X(fightCowardly, "FightCowardly", 0, 0, 100)      \
	X(fightNormal, "FightNormal", 50, 0, 100)         \
	X(fightBrave, "FightBrave", 100, 0, 100)          \
	X(fleeCowardly, "FleeCowardly", 1, 0, 1)          \
	X(fleeNormal, "FleeNormal", 1, 0, 1)

namespace Settings
{
#define DECLARE(name, key, def, min, max) inline std::atomic<int> name{ def };
	SETTINGS_LIST(DECLARE)
#undef DECLARE

	void Load();
	void Save();
}
