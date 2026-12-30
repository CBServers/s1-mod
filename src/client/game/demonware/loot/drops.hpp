#pragma once

#include "store.hpp"

namespace demonware::loot
{
	drop roll_drop(drop_type type);

	// Makes the game ask for the waiting drops
	void refresh_drops(drop_type type);

	// Adds a rolled drop to loot.json and tells the game about it
	bool give_drop(drop_type type);

	// Gives what mp/allChallengesTable.csv lists for each completed challenge
	void give_challenge_rewards(std::vector<uint32_t> challenges);
}
