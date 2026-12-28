#pragma once

#include "game/game.hpp"

// Joins a party in another mode: the launcher restarts the game there and hands the party back to it.
namespace party_relaunch
{
	// Main thread. False when that mode is none the game can be started in. The token comes from an invite, or is "".
	bool ask(const game::netadr_s& leader, int play_mode, const std::string& token);

	// The player's answer to the question, from the menu.
	void answer(const std::string& id, bool restart);

	// The launcher's answer, any thread.
	void handle_ack(const std::string& id, bool accepted, const std::string& reason);
}
