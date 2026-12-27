#pragma once

// Свои звуки: WAV-файлы из Data/SKSE/Plugins/SprintBump/Sounds
namespace Sounds
{
	enum class Group
	{
		kNpc,
		kSmall,
		kLarge
	};

	void Reload();  // перечитать папку
	// false, если своего файла для этого случая нет
	bool Play(Group a_group, bool a_ragdoll, float a_volume);
}
