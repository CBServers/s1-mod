#pragma once

#include <optional>
#include <string>

namespace discord
{
	struct party_setting
	{
		std::string level; // as the launcher names it
		bool can_change{false};
	};

	// Semantic game state shared by native RPC and launcher IPC; strings are color-stripped and truncated.
	struct presence_state
	{
		bool in_game{false};
		std::string mapname;     // raw map key, empty in menu
		std::string map_display; // friendly map name
		std::string gametype;    // friendly gametype name
		std::string gametype_raw; // raw gametype key, for the launcher's party-id flags
		bool openable{false};    // hosting a private match friends have to ask for
		std::string mode;        // short key: "mp" / "zm" / "sv" / "sp"
		std::string server_name; // public dedicated server only, else empty
		std::string match_id;    // opaque identity of the match, shared by everyone in it
		int players{0};
		int max_players{0};
		std::optional<party_setting> party_privacy; // while there is a party to have one
	};

	presence_state get_presence_state();

	// Short play-mode key ("mp"/"zm"/"sv"), valid for the whole process and readable off the main thread.
	std::string get_current_mode();

	// How a friend joins us, in the launcher's unified-secret terms.
	struct join_transport
	{
		bool is_nat{false};
		std::string ip;             // direct: server address
		int port{0};
		std::string token;          // nat: host punch token
		std::string rendezvous_host;
		int rendezvous_port{0};
		std::string fallback_ip;    // nat: host's reachable endpoint (port-forward/VPN/public)
		int fallback_port{0};
	};

	struct join_offer
	{
		std::optional<join_transport> join;   // where a friend's Join leads, empty when not joinable
		std::optional<join_transport> invite; // where only invites and approved requests lead
		std::optional<bool> direct_join;      // whether Join works without asking the player first
	};

	join_offer get_join_offer();

	// Queue a structured join to run once the game is ready (routing a mid-load invite would crash).
	void queue_join(const std::string& token, const std::string& address);

	// The same into the party of whoever has this token or address.
	void queue_party_join(const std::string& token, const std::string& address);

	// Launcher ownership signal from the IPC pipe; the native RPC goes silent while the launcher owns presence.
	void set_launcher_presence_owner(bool launcher_owns);
}
