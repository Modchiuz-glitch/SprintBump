#pragma once

// X(переменная, ключ в INI, значение по умолчанию, минимум, максимум)
#define SETTINGS_LIST(X)                              \
	X(enabled, "Enabled", 1, 0, 1)                    \
	X(debugLog, "DebugLog", 1, 0, 1)                  \
	/* сила PushActorAway и дистанция: отдельно */    \
	X(forceNpc, "ForceNpc", 5, 1, 10)                 \
	X(forceCreature, "ForceCreature", 3, 1, 10)       \
	X(radiusNpc, "RadiusNpc", 100, 40, 160)           \
	X(radiusCreature, "RadiusCreature", 70, 30, 160)  \
	X(largeSize, "LargeSizePercent", 100, 0, 200)     \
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
	X(lyingImpulseNpc, "LyingImpulseNpc", 150, 10, 1000)           \
	X(lyingImpulseCreature, "LyingImpulseCreature", 100, 10, 1000) \
	/* куры и мелкие */                               \
	X(chickenRunFall, "ChickenFallOnRun", 1, 0, 1)    \
	X(smallRunFall, "SmallFallOnRun", 0, 0, 1)        \
	X(chanceCreature, "ChanceSmallCreature", 100, 0, 100) \
	/* замедление игрока при столкновении */          \
	X(slow, "Slow", 1, 0, 1)                          \
	X(slowPercent, "SlowPercent", 30, 5, 60)          \
	X(slowMs, "SlowMs", 500, 100, 1500)               \
	/* легкое шатание игрока (тряска камеры) */       \
	X(playerShake, "PlayerShake", 1, 0, 1)            \
	X(shakeRun, "ShakeRun", 15, 0, 100)               \
	X(shakeSprint, "ShakeSprint", 40, 0, 100)         \
	X(shakeMs, "ShakeMs", 250, 50, 1000)              \
	X(creatureShake, "CreatureShake", 1, 0, 1)        \
	X(shakeRunCreature, "ShakeRunCreature", 15, 0, 100)       \
	X(shakeSprintCreature, "ShakeSprintCreature", 40, 0, 100) \
	X(shakeMsCreature, "ShakeMsCreature", 250, 50, 1000)      \
	/* покачивание плеч игрока, только NPC */         \
	X(sway, "ShoulderSway", 1, 0, 1)                  \
	X(swayRun, "ShoulderSwayRun", 40, 0, 100)         \
	X(swaySprint, "ShoulderSwaySprint", 80, 0, 100)   \
	X(swayMs, "ShoulderSwayMs", 450, 150, 1200)       \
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
	X(levelDiff, "LevelClashDiff", 5, 0, 50)          \
	X(staggerDelay, "StaggerDelayMs", 400, 0, 1500)   \
	/* обычный бег */                                 \
	X(runStagger, "RunStagger", 1, 0, 1)              \
	X(runChanceNpc, "RunStaggerChanceNpc", 100, 0, 100)           \
	X(runStrengthNpc, "RunStaggerStrengthNpc", 1, 0, 100)         \
	X(runChanceCreature, "RunStaggerChanceCreature", 100, 0, 100) \
	X(runStrengthCreature, "RunStaggerStrengthCreature", 1, 0, 100) \
	/* шатание на спринте */                          \
	X(sprintChanceNpc, "SprintStaggerChanceNpc", 100, 0, 100)     \
	X(sprintStrengthNpc, "SprintStaggerStrengthNpc", 100, 0, 100) \
	X(sprintChanceCreature, "SprintStaggerChanceCreature", 100, 0, 100)    \
	X(sprintStrengthCreature, "SprintStaggerStrengthCreature", 50, 0, 100) \
	X(runCooldown, "RunCooldown", 1, 1, 10)           \
	/* реплика после падения */                       \
	X(getUpLine, "GetUpLine", 1, 0, 1)                \
	/* звуки */                                       \
	X(sound, "Sound", 1, 0, 1)                        \
	X(customSounds, "CustomSounds", 1, 0, 1)          \
	X(npcStaggerSound, "NpcStaggerSound", 0, 0, 2)    \
	X(npcStaggerVolume, "NpcStaggerVolume", 70, 0, 100)     \
	X(npcRagdollSound, "NpcRagdollSound", 2, 0, 2)    \
	X(npcRagdollVolume, "NpcRagdollVolume", 90, 0, 100)     \
	X(smallStaggerSound, "SmallStaggerSound", 0, 0, 2) \
	X(smallStaggerVolume, "SmallStaggerVolume", 35, 0, 100) \
	X(smallRagdollSound, "SmallRagdollSound", 0, 0, 2) \
	X(smallRagdollVolume, "SmallRagdollVolume", 50, 0, 100) \
	X(largeStaggerSound, "LargeStaggerSound", 2, 0, 2) \
	X(largeStaggerVolume, "LargeStaggerVolume", 100, 0, 100) \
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
