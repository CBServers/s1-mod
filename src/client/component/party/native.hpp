#pragma once

#include "game/game.hpp"

#include <utils/info_string.hpp>

namespace native_party
{
	// In every mode of the multiplayer game, never in the campaign or on a dedicated server.
	bool is_enabled();

	bool is_session_ready(const game::PartyData* party);

	// Also while the party sleeps, which it does during a lobby or a match.
	bool is_leading_party();

	// Names the party we are in, the same for everyone in it and from the menu into the match; "" without one.
	std::string get_party_id();

	// The leader counts too.
	int count_members(const game::PartyData* party);

	int find_member(const game::PartyData* party, const game::netadr_s& address);

	// To everyone in the party we lead, or to our leader.
	void send_to_party(const std::string& command, const std::string& data);

	// Joining closes the virtual lobby, which goes wrong while it is still loading.
	bool is_menu_ready();

	// Looks like something from an invite.
	bool is_token(const std::string& text);

	// The engine is on its way into a party or a lobby, which nothing may interrupt.
	bool is_engine_joining();

	// Also while a party_join is still asking.
	bool is_joining();

	// Whether this player may connect to the match we host: invited, in our party, or in the match already. Any thread.
	bool may_enter(const game::netadr_s& from);

	// Asks the leader first, then joins the party or the match they host. Without a token the address is the leader's.
	void join_for_launcher(const std::string& token, const std::string& address);

	const char* get_last_refusal();
	void clear_last_refusal();

	// Tells a player who may join us how: into the party we lead, or into the match we host.
	void add_session_info(const game::netadr_s& target, utils::info_string& info);

	// Drop a party_join that is still asking; a newer join or connect replaces it.
	void cancel_join();

	// True when the answer belongs to a party_join and the normal connect must not see it.
	bool handle_info_response(const game::netadr_s& target, const utils::info_string& info);

	// Tells the others we are gone instead of leaving them to a timeout.
	void leave_on_quit();

	// Takes leave_on_quit back when the game stays open after all.
	void start_own_party();
}
