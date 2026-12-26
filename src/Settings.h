#pragma once

namespace Settings
{
	inline std::atomic<bool> enabled{ true };
	inline std::atomic<bool> skipFollowers{ true };
	inline std::atomic<bool> debugLog{ false };

	inline std::atomic<int> force{ 5 };             // сила PushActorAway, 1..100
	inline std::atomic<int> chanceCowardly{ 100 };  // %
	inline std::atomic<int> chanceNormal{ 65 };     // %
	inline std::atomic<int> chanceStrong{ 90 };     // %
	inline std::atomic<int> strongLevel{ 25 };      // с какого уровня NPC "сильный"
	inline std::atomic<int> radius{ 80 };           // дистанция столкновения, игровые единицы
	inline std::atomic<int> cooldown{ 3 };          // секунды до повторной проверки того же NPC

	void Load();
	void Save();
}
