#pragma once

#include "game/game.hpp"

// Brings the party into the leader's private match and keeps it alive while the leader is in a lobby or a match.
namespace party_lobby
{
	// A member who asks to join again has restarted. During a match the engine would drop a player by the wrong number.
	void forget_old_member(game::PartyData* party, const game::netadr_s& from);

	// True when the party message is dealt with and the engine must not see it.
	bool handle_message(game::PartyData* party, const char* command, const game::netadr_s& from);
}
