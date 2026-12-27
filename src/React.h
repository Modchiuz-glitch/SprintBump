#pragma once

// Все, что происходит после столкновения: шатание, отложенное падение,
// бегство и кулачный бой.
namespace React
{
	void Stagger(RE::PlayerCharacter* a_player, RE::Actor* a_target);
	void Knockdown(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact);
	void StaggerThenKnockdown(RE::PlayerCharacter* a_player, RE::Actor* a_target, bool a_canReact);
	bool IsBusy(RE::Actor* a_target);          // уже шатается и скоро упадет
	bool IsOnlyBrawl(RE::PlayerCharacter* a_player);  // бой состоит только из нашей драки
	void Update(RE::PlayerCharacter* a_player);
	void Reset();
}
