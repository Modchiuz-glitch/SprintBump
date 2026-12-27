#pragma once

// Покачивание плеч и рук игрока при столкновении с NPC: кости поворачиваются
// поверх обычной анимации, поэтому бег и спринт не прерываются.
namespace Sway
{
	void Install();
	// a_side > 0: NPC справа
	void Start(bool a_sprint, float a_side);
	void Reset();
}
