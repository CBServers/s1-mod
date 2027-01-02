#pragma once

#include "game/game.hpp"

#include <utils/info_string.hpp>

// Brings the party along when its leader joins a dedicated server, and keeps it alive while its players are in a match.
namespace party_follow
{
	// Called with the server's answer. False when the player is asked something first, the choice then connects again.
	bool begin(const game::netadr_s& server, const utils::info_string& info);

	bool is_on_dedicated_server();

	// Whether leaving this match alone leaves the party: a member where the leader is, a leader who leaves members behind.
	bool leaves_party();

	// What the pause menu does when a player leaves without ending the party.
	void leave_match();

	// Loading blocks the game, so tell the others before it starts.
	void announce_loading();
}
