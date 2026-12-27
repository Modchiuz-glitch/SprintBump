#pragma once

namespace Bump
{
	void Install();  // хук обновления игрока
	void OnSave();   // вернуть скорость перед сохранением
	void Reset();    // очистить память о столкновениях (загрузка сейва)
}
