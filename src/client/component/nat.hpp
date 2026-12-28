#pragma once

#include <string>
#include "game/game.hpp"

namespace nat
{
	// The primary adapter's LAN IP via the UDP-connect trick, "" on failure (async-safe).
	std::string get_local_ip();

	// Called with the host's address instead of connecting to it.
	using path_callback = std::function<void(const game::netadr_s& host)>;

	// The token of the match we host while friends may join it, else "" (session lifecycle is internal).
	std::string current_token();

	// Same, but retained while the match is merely closed to friends; dropped when the match ends.
	// Identity has to outlive a close or members stop recognising the host as being in their match.
	std::string hosted_session_token();

	// Token of the punched session we joined, "" when we didn't join one. Lets a joiner derive the
	// same match identity as the host.
	std::string joined_session_token();

	// We joined the match that goes with this token.
	void adopt_session(const std::string& token);

	// Hosting a private match, not just a lobby in the menus.
	bool is_hosting_match();

	// Host side: whether this player may have our party or our match (any thread).
	bool may_join(const game::netadr_s& from);

	// What an invite carries, "" while nobody may join (main thread only).
	std::string invite_token();

	// The party's privacy has changed: replaces the token when it got stricter (main thread only).
	void apply_party_privacy();

	// We host a match or lead a party that friends can reach from here, and there is room (main thread only).
	bool can_offer();

	// The token to hand to friends, "" while they can't come in or the rendezvous doesn't know it yet (main thread only).
	std::string offered_token();

	// Friends have to ask first.
	bool accepts_join_requests();

	// Nobody can join our match or our party yet, an invite opens it.
	bool can_open_to_friends();

	// Let friends into what we host or lead, invited ones only when party privacy decides that.
	bool open_to_friends();

	// The host's reachable endpoint ("ip:port") that goes with invite_token, or "".
	std::string get_host_endpoint();

	// The rendezvous server the joiner punches through (defaults if dvars not yet registered).
	void get_rendezvous(std::string& host, int& port);

	// Joiner: punch toward the host; on failure connect fallback_address, else error.
	void begin_join(const std::string& token, const std::string& fallback_address, path_callback on_path = {});

	// Drop a join that is still punching.
	void cancel_join();

	// The connect query reached our own game (same-NAT hairpin): drop that candidate and keep punching.
	// False when there is no punch to resume (main thread only).
	bool on_self_connect(const game::netadr_s& target);
}
