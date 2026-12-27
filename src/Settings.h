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
	/* легкое шатание игрока (тряска камеры) */       \
	X(playerShake, "PlayerShake", 1, 0, 1)            \
	X(shakeRun, "ShakeRun", 15, 0, 100)               \
	X(shakeSprint, "ShakeSprint", 40, 0, 100)         \
	X(shakeMs, "ShakeMs", 250, 50, 1000)              \
	/* шатание игрока о крупных существ, % */         \
	X(pushDragon, "PlayerStaggerDragon", 100, 0, 100) \
	X(pushGiant, "PlayerStaggerGiant", 100, 0, 100)   \
	X(pushMammoth, "PlayerStaggerMammoth", 100, 0, 100) \
	X(pushHorker, "PlayerStaggerHorker", 70, 0, 100)  \
	X(pushBeast, "PlayerStaggerBearTroll", 60, 0, 100) \
	X(pushCow, "PlayerStaggerCow", 50, 0, 100)        \
	X(pushHorse, "PlayerStaggerHorse", 50, 0, 100)    \
	X(pushOther, "PlayerStaggerOther", 30, 0, 100)    \
	/* уровень + тяжелая броня */                     \
	X(levelClash, "LevelClash", 1, 0, 1)              \
	X(staggerDelay, "StaggerDelayMs", 400, 0, 1500)   \
	/* обычный бег */                                 \
	X(runStagger, "RunStagger", 1, 0, 1)              \
	X(runChance, "RunStaggerChance", 100, 0, 100)     \
	X(runStrength, "RunStaggerStrength", 25, 0, 100)  \
	X(runCooldown, "RunCooldown", 1, 1, 10)           \
	/* реплика после падения */                       \
	X(getUpLine, "GetUpLine", 1, 0, 1)                \
	/* звуки */                                       \
	X(sound, "Sound", 1, 0, 1)                        \
	X(staggerSound, "StaggerSound", 0, 0, 2)          \
	X(staggerVolume, "StaggerSoundVolume", 70, 0, 100) \
	X(ragdollSound, "RagdollSound", 2, 0, 2)          \
	X(ragdollVolume, "RagdollSoundVolume", 90, 0, 100) \
	/* шансы */                                       \
	X(chanceCowardly, "ChanceCowardly", 100, 0, 100)  \
	X(chanceNormal, "ChanceNormal", 65, 0, 100)       \
	X(chanceStrong, "ChanceStrong", 90, 0, 100)       \
	X(strongLevel, "StrongLevel", 25, 1, 100)         \
	/* после падения */                               \
	X(reactions, "Reactions", 1, 0, 1)                \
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
