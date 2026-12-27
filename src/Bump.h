#pragma once

namespace Bump
{
	void Install();  // хук обновления игрока
	void Reset();    // очистить память о столкновениях (загрузка сейва)
	void BeforeSave();  // снять замедление, чтобы оно не попало в сейв
	void Pause(RE::FormID a_id);  // начать паузу для этого NPC
}
