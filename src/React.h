#pragma once

#include "Actors.h"
#include "Sounds.h"

// Все, что происходит после столкновения: шатание, падение, звуки,
// реплики, бегство и кулачная дуэль.
namespace React
{
	// NPC шатается (сидящих и занятых сначала поднимает)
	void Stagger(RE::PlayerCharacter* a_player, RE::Actor* a_target, float a_magnitude = 0.5f);
	// Игрок шатается от крупного существа; спринт прерывается
	void StaggerPlayer(RE::PlayerCharacter* a_player, RE::Actor* a_from, float a_magnitude);
	// Легкая имитация шатания игрока (тряска камеры), спринт не прерывается
	void ShakePlayer(RE::PlayerCharacter* a_player, bool a_creature, bool a_sprint);
	// Звук по виду цели: NPC, мелкое или крупное существо
	void PlayImpact(RE::Actor* a_target, bool a_ragdoll);
	void PlayImpact(RE::Actor* a_target, Sounds::Group a_group, bool a_ragdoll);
	void Knockdown(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact);
	void StaggerThenKnockdown(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact, float a_magnitude);
	bool IsBusy(RE::Actor* a_target);                 // уже шатается и скоро упадет
	bool IsOnlyBrawl(RE::PlayerCharacter* a_player);  // бой состоит только из нашей дуэли
	void Update(RE::PlayerCharacter* a_player);
	void Reset();
}
