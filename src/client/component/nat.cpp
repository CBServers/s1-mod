#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "command.hpp"
#include "console.hpp"
#include "ipc.hpp"
#include "nat.hpp"
#include "network.hpp"
#include "party.hpp"
#include "party/follow.hpp"
#include "party/native.hpp"
#include "party/privacy.hpp"
#include "scheduler.hpp"
#include "toast.hpp"
#include "upnp.hpp"

#include "game/ui_scripting/execution.hpp"

#include <utils/concurrency.hpp>
#include <utils/cryptography.hpp>
#include <utils/string.hpp>

#include <atomic>
#include <mutex>

#include <ws2tcpip.h> // inet_pton / inet_ntop (WinSock2 + iphlpapi come from std_include)

namespace nat
{
	namespace
	{
		game::dvar_t* rendezvous_ip{};
		game::dvar_t* rendezvous_port{};
		game::dvar_t* nat_open_dvar{};
		game::dvar_t* auto_open_dvar{};

		using party_privacy::level;

		constexpr auto JOINED_TOKEN_GRACE = 15s;
		constexpr auto AUTHORIZED_PEER_TTL = 30min; // a joiner may download content first
		constexpr size_t MAX_AUTHORIZED_PEERS = 64;
		constexpr auto REFUSED_GRACE = 2s; // for another address to confirm the token

		// All state below is touched only on the main thread, unless it has a lock.
		bool match_open{}; // without parties: the host's choice for this match
		bool auto_open_applied{}; // nat_autoOpen fires once per match, so a later manual close sticks
		std::string host_token{}; // non-empty while friends can join; the same in the party and the matches we host
		level token_level{level::closed}; // the loosest level host_token was offered at, a stricter one replaces it
		std::string registered_token{}; // the host_token the rendezvous has heard of
		std::string hosted_token{}; // last host_token, retained across a close so the match keeps its identity
		std::string joined_token{}; // token of the punched session we joined; cleared when we leave
		std::chrono::steady_clock::time_point joined_token_deadline{};
		game::netadr_s joined_host{}; // where joined_token leads
		std::string observed_public_endpoint{}; // our public endpoint, reflected by the rendezvous

		struct punch_attempt
		{
			bool active = false;
			bool joining = false; // true => we issue "connect" on success
			bool connected = false;
			bool expired = false; // joiner: the rendezvous doesn't know the token
			std::string token{};
			std::string fallback_address{}; // joiner-only: tried on timeout
			std::vector<game::netadr_s> candidates{};
			std::vector<game::netadr_s> rejected{}; // candidates that turned out to be our own game
			path_callback on_path{}; // joiner: takes over from the usual connect
			std::chrono::steady_clock::time_point deadline{};
			std::chrono::steady_clock::time_point next_rendezvous_retry{}; // joiner: privJoin until candidates arrive
		};

		punch_attempt punch{}; // we join someone
		punch_attempt host_punch{}; // someone joins us, which can happen at the same time

		// Players who proved they hold host_token.
		struct authorized_peer
		{
			game::netadr_s address{};
			std::chrono::steady_clock::time_point deadline{};
		};

		// The server asks too, when someone connects.
		utils::concurrency::container<std::vector<authorized_peer>> authorized_peers;

		// The rendezvous DNS result, resolved off-thread; guarded by rendezvous_mutex.
		std::mutex rendezvous_mutex;
		std::string rendezvous_key;     // "host:port" the cache was resolved for
		std::string rendezvous_numeric; // resolved "ip:port", empty if resolution failed
		std::atomic_bool rendezvous_resolving{false};

		// Frontend menus can run a virtual lobby map with cgame up, so exclude it.
		bool is_in_match()
		{
			return game::CL_IsCgameInitialized() && !game::VirtualLobby_Loaded();
		}

		// A listen-server private match: a local server is running and we're in-game, not the frontend.
		bool is_hosting()
		{
			return game::environment::is_mp() && game::SV_Loaded() && is_in_match();
		}

		level offered_level()
		{
			if (native_party::is_enabled())
			{
				return party_privacy::get_level();
			}

			return is_hosting() && match_open ? level::friends_only : level::closed;
		}

		bool is_open_to_friends()
		{
			return offered_level() <= level::friends_only;
		}

		void authorize_peer(const game::netadr_s& address)
		{
			authorized_peers.access([&](std::vector<authorized_peer>& peers)
			{
				const auto now = std::chrono::steady_clock::now();
				std::erase_if(peers, [&](const authorized_peer& peer)
				{
					return now >= peer.deadline || network::are_addresses_equal(peer.address, address);
				});

				if (peers.size() >= MAX_AUTHORIZED_PEERS)
				{
					peers.erase(peers.begin());
				}

				peers.push_back({address, now + AUTHORIZED_PEER_TTL});
			});
		}

		bool is_authorized(const game::netadr_s& address)
		{
			return authorized_peers.access<bool>([&](const std::vector<authorized_peer>& peers)
			{
				const auto now = std::chrono::steady_clock::now();
				return std::ranges::any_of(peers, [&](const authorized_peer& peer)
				{
					return now < peer.deadline && network::are_addresses_equal(peer.address, address);
				});
			});
		}

		// With parties a token is an invite, so a log someone shares must not hold one.
		std::string for_log(const std::string& token)
		{
			return native_party::is_enabled() ? token.substr(0, 4) + ".." : token;
		}

		bool is_joinable()
		{
			return is_hosting() || (native_party::is_enabled() && native_party::is_leading_party());
		}

		void update_host_session();

		// Blocking; async pipeline only.
		std::string resolve_ipv4(const std::string& host)
		{
			addrinfo hints{};
			hints.ai_family = AF_INET;
			hints.ai_socktype = SOCK_DGRAM;

			addrinfo* result = nullptr;
			if (getaddrinfo(host.data(), nullptr, &hints, &result) != 0 || !result)
			{
				return {};
			}

			char buffer[INET_ADDRSTRLEN]{};
			inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(result->ai_addr)->sin_addr, buffer, sizeof(buffer));
			freeaddrinfo(result);
			return buffer;
		}

		// Non-blocking: uses the cached DNS result and kicks an async resolve when it's missing/stale.
		bool get_rendezvous_server(game::netadr_s& address)
		{
			if (!rendezvous_ip || !rendezvous_port)
			{
				return false;
			}

			const std::string key = utils::string::va("%s:%s",
				rendezvous_ip->current.string, rendezvous_port->current.string);

			std::string numeric;
			{
				std::lock_guard<std::mutex> lock(rendezvous_mutex);
				if (rendezvous_key == key)
				{
					numeric = rendezvous_numeric;
				}
			}

			if (numeric.empty())
			{
				if (!rendezvous_resolving.exchange(true))
				{
					scheduler::once([key]
					{
						const auto sep = key.rfind(':');
						const auto ip = resolve_ipv4(key.substr(0, sep));

						std::lock_guard<std::mutex> lock(rendezvous_mutex);
						rendezvous_key = key;
						rendezvous_numeric = ip.empty() ? std::string{} : ip + key.substr(sep);
						rendezvous_resolving = false;
					}, scheduler::pipeline::async);
				}
				return false;
			}

			address = network::address_from_string(numeric);
			return address.type != game::NA_BAD;
		}

		uint16_t get_local_port()
		{
			if (const auto bound = network::get_bound_port())
			{
				return bound;
			}

			const auto* dvar = game::Dvar_FindVar("net_port");
			const auto port = dvar ? dvar->current.integer : 0;
			if (port >= 1024 && port <= 65535)
			{
				return static_cast<uint16_t>(port);
			}

			return 27016;
		}

		std::string make_address(const std::string& host, const uint16_t port)
		{
			if (host.empty() || port < 1024)
			{
				return {};
			}

			const auto parsed = network::address_from_string(utils::string::va("%s:%hu", host.data(), port));
			if (!network::is_connectable_address(parsed))
			{
				return {};
			}

			return network::address_to_string(parsed);
		}

		std::string get_local_candidate()
		{
			const auto ip = get_local_ip();
			if (ip.empty())
			{
				return {};
			}

			return ip + ":" + std::to_string(get_local_port());
		}

		// A Radmin (26.x) / Hamachi (25.x) address, if present; these VPNs bypass NAT.
		std::string get_vpn_candidate()
		{
			ULONG length = 15000;
			std::vector<unsigned char> buffer(length);
			auto* adapter_info = reinterpret_cast<IP_ADAPTER_INFO*>(buffer.data());

			if (GetAdaptersInfo(adapter_info, &length) == ERROR_BUFFER_OVERFLOW)
			{
				buffer.resize(length);
				adapter_info = reinterpret_cast<IP_ADAPTER_INFO*>(buffer.data());
			}

			if (GetAdaptersInfo(adapter_info, &length) != NO_ERROR)
			{
				return {};
			}

			std::string radmin_ip;
			std::string hamachi_ip;

			for (auto* adapter = adapter_info; adapter; adapter = adapter->Next)
			{
				const std::string ip = adapter->IpAddressList.IpAddress.String;
				if (ip == "0.0.0.0" || ip.empty())
				{
					continue;
				}

				if (ip.rfind("26.", 0) == 0)
				{
					radmin_ip = ip;
				}
				else if (ip.rfind("25.", 0) == 0)
				{
					hamachi_ip = ip;
				}
			}

			const auto& vpn_ip = !radmin_ip.empty() ? radmin_ip : hamachi_ip;
			return vpn_ip.empty() ? std::string{} : make_address(vpn_ip, get_local_port());
		}

		struct endpoint_candidates
		{
			std::string lan;
			std::string vpn;
		};

		// LAN/VPN probes (socket + adapter enumeration) are syscall-heavy; refresh at most once a minute.
		const endpoint_candidates& get_candidates()
		{
			static endpoint_candidates cached{};
			static std::chrono::steady_clock::time_point expiry{};

			const auto now = std::chrono::steady_clock::now();
			if (now >= expiry)
			{
				cached.lan = get_local_candidate();
				cached.vpn = get_vpn_candidate();
				expiry = now + 60s;
			}

			return cached;
		}

		std::string generate_token()
		{
			uint8_t data[8]{};
			utils::cryptography::random::get_data(data, sizeof(data));
			return utils::string::dump_hex(std::string(reinterpret_cast<char*>(data), sizeof(data)), "");
		}

		bool send_to_rendezvous(const std::string& command, const std::string& token)
		{
			game::netadr_s addr{};
			if (!get_rendezvous_server(addr))
			{
				console::warn("[nat] could not resolve rendezvous server\n");
				return false;
			}

			auto data = token;
			const auto& candidates = get_candidates();
			if (!candidates.lan.empty())
			{
				data += " " + candidates.lan;
			}
			if (!candidates.vpn.empty())
			{
				data += " " + candidates.vpn;
			}

			network::send(addr, command, data);
			return true;
		}

		// Punching a candidate carrying one of our own IPs acks our own punch and connects us to ourselves.
		bool is_own_address(const game::netadr_s& address)
		{
			const auto& own_candidates = get_candidates();
			for (const auto& own : {own_candidates.lan, own_candidates.vpn})
			{
				if (own.empty())
				{
					continue;
				}

				// Another port on our IP is another game on this PC, or nobody.
				const auto parsed = network::address_from_string(own);
				if (network::are_addresses_equal(parsed, address))
				{
					return true;
				}
			}

			// Same public IP on a different port can be a real host behind our NAT (hairpin); same port is us.
			if (!observed_public_endpoint.empty())
			{
				const auto parsed = network::address_from_string(observed_public_endpoint);
				if (network::are_addresses_equal(parsed, address))
				{
					return true;
				}
			}

			return false;
		}

		bool is_rejected(const punch_attempt& attempt, const game::netadr_s& address)
		{
			return std::ranges::any_of(attempt.rejected, [&](const game::netadr_s& rejected)
			{
				return network::are_addresses_equal(rejected, address);
			});
		}

		void add_candidate(punch_attempt& attempt, const game::netadr_s& address)
		{
			if (!network::is_ip_address(address))
			{
				return;
			}

			if (is_own_address(address) || is_rejected(attempt, address))
			{
				console::info("[nat] ignoring own-address candidate %s\n", network::address_for_log(address).data());
				return;
			}

			for (const auto& existing : attempt.candidates)
			{
				if (network::are_addresses_equal(existing, address))
				{
					return;
				}
			}

			attempt.candidates.push_back(address);
		}

		void send_punch_round(const punch_attempt& attempt)
		{
			for (const auto& candidate : attempt.candidates)
			{
				network::send(candidate, "punch", attempt.token);
			}

			// The fallback has to prove the token too, or an invite only host refuses it.
			if (native_party::is_enabled() && attempt.joining && !attempt.fallback_address.empty())
			{
				const auto fallback = network::address_from_string(attempt.fallback_address);
				if (network::is_connectable_address(fallback) && !is_own_address(fallback))
				{
					network::send(fallback, "punch", attempt.token);
				}
			}
		}

		void issue_connect(const std::string& address)
		{
			const auto target = network::address_from_string(address);
			if (!network::is_connectable_address(target))
			{
				console::error("[nat] refusing to connect to unconnectable address %s\n", network::address_for_log(address).data());
				return;
			}

			if (punch.on_path)
			{
				const auto on_path = punch.on_path;
				on_path(target);
				return;
			}

			console::info("[nat] connecting to %s\n", network::address_for_log(address).data());
			// party::connect directly; skips a command-buffer round trip.
			party::connect(target);

			// Adopt the host's token as our match identity only once we actually connect, so a
			// punch that never lands can't mislabel the match we're still sitting in.
			if (punch.joining)
			{
				adopt_session(punch.token);
			}
		}

		// Opens the error popup the way the menu state switch does; Com_Error would also restart the frontend LUI.
		void show_error_popup(const char* message)
		{
			ui_scripting::leave_menu("popup_acceptinginvite");
			game::Com_SetErrorMessage(message, "MENU_ERROR");
			game::LUI_OpenMenu(0, "error_popmenu", 1, 0, 0);
		}

		void show_join_error()
		{
			if (native_party::is_enabled())
			{
				const auto* message = punch.expired
					? "The party is closed, or you need a new invite."
					: "Could not reach the party. The leader may be on a restricted network (e.g. a mobile hotspot).";

				console::error("[nat] %s\n", message);
				if (is_in_match())
				{
					toast::show("PARTY", "Could not join", message);
				}
				else
				{
					show_error_popup(message);
				}
				return;
			}

			const auto* message = punch.expired
				? "That invite does not work. Try again in a moment, or ask for a new one."
				: "Could not reach the host. They may be on a restricted network (e.g. a mobile "
				"hotspot). Ask them to host on home Wi-Fi, port-forward, or use a VPN like Radmin.";

			console::error("[nat] %s\n", message);
			show_error_popup(message);
		}

		void feed_candidates(punch_attempt& attempt, const std::vector<std::string>& candidate_strings)
		{
			for (const auto& candidate : candidate_strings)
			{
				if (candidate.empty())
				{
					continue;
				}

				add_candidate(attempt, network::address_from_string(candidate));
			}
		}

		// Retires the joined session's identity once we're out of a match (there is no disconnect
		// hook). Grace-period based: map changes drop the in-game flag briefly, and losing the token
		// on every load screen would silently disable same-match detection for the rest of the session.
		void update_joined_session()
		{
			if (joined_token.empty())
			{
				return;
			}

			// Loading a map can take longer than the grace period.
			const auto is_loading = native_party::is_enabled() && party::is_connecting();

			const auto now = std::chrono::steady_clock::now();
			if (punch.active || is_loading || is_in_match())
			{
				joined_token_deadline = now + JOINED_TOKEN_GRACE;
			}
			else if (now >= joined_token_deadline)
			{
				joined_token.clear();
			}
		}

		// A party that has just opened is offered to friends right away, so the rendezvous has to know it by then.
		void register_early()
		{
			static std::chrono::steady_clock::time_point next_try{};
			const auto now = std::chrono::steady_clock::now();
			if (native_party::is_enabled() && now >= next_try && is_joinable() && offered_level() != level::closed
				&& (host_token.empty() || registered_token != host_token))
			{
				next_try = now + 1s;
				update_host_session();
			}
		}

		void punch_frame()
		{
			update_joined_session();
			register_early();

			if (host_punch.active)
			{
				host_punch.active = std::chrono::steady_clock::now() <= host_punch.deadline;
				send_punch_round(host_punch);
			}

			if (!punch.active)
			{
				return;
			}

			// Retry privJoin (UDP loss / DNS still resolving) until the rendezvous answers with candidates.
			const auto now = std::chrono::steady_clock::now();
			if (punch.joining && punch.candidates.empty() && now >= punch.next_rendezvous_retry)
			{
				send_to_rendezvous("privJoin", punch.token);
				punch.next_rendezvous_retry = now + 1s;
			}

			if (std::chrono::steady_clock::now() > punch.deadline)
			{
				if (!punch.connected && punch.joining)
				{
					// Whoever leads a party has to confirm the token, or this would go round the party's privacy.
					if (!punch.fallback_address.empty() && !native_party::is_enabled())
					{
						console::info("[nat] no direct path; trying fallback %s\n", network::address_for_log(punch.fallback_address).data());
						issue_connect(punch.fallback_address);
					}
					else
					{
						console::warn("[nat] join failed for token=%s (no direct path)\n", for_log(punch.token).data());
						show_join_error();
					}
				}

				punch.active = false;
				return;
			}

			send_punch_round(punch);
		}

		void apply_match_state()
		{
			static auto was_open = false;

			const auto current = is_hosting() ? offered_level() : level::closed;
			const auto open = current <= level::friends_only;
			if (std::exchange(was_open, open) != open && nat_open_dvar)
			{
				game::Dvar_SetBool(nat_open_dvar, open);
			}
		}

		void set_match_open(const bool open)
		{
			match_open = open;
			auto_open_applied = true; // any choice uses up this match's auto-open, so a manual close isn't undone
			if (open)
			{
				upnp::ensure_mapped(); // retry a startup mapping the router was too slow for
			}
		}

		// One token for our party and the matches we host, so an invite outlives a match start or end.
		void update_host_session()
		{
			// is_hosting() excludes the frontend menu, where SV_Loaded is also true.
			if (!is_hosting())
			{
				// Left the match: the identity dies with it, unlike a mere close to friends.
				hosted_token.clear();
				auto_open_applied = false;
				match_open = false;
			}
			else if (!is_open_to_friends() && !auto_open_applied && auto_open_dvar && auto_open_dvar->current.enabled)
			{
				// Opted in from the private match lobby's match settings before starting.
				set_match_open(true);
				toast::show("OPEN TO FRIENDS", "Friends can now join this match.");
			}

			apply_match_state();

			// Whoever saw the token under a looser level could still use it.
			const auto current = offered_level();
			if (!host_token.empty() && (current == level::closed || current > token_level))
			{
				console::info("[nat] %s, dropping token=%s\n", party_privacy::get_name(current), for_log(host_token).data());
				host_token.clear();
				registered_token.clear();
				host_punch = {};
				authorized_peers.access([](std::vector<authorized_peer>& peers) { peers.clear(); });
				observed_public_endpoint.clear();
			}

			if (current == level::closed)
			{
				return;
			}

			if (host_token.empty())
			{
				host_token = generate_token();
				token_level = current;
				console::info("[nat] %s, token=%s\n", party_privacy::get_name(current), for_log(host_token).data());
			}

			token_level = std::min(token_level, current);
			if (is_hosting())
			{
				hosted_token = host_token;
			}

			if (!is_joinable())
			{
				registered_token.clear();
			}
			else if (send_to_rendezvous("privRegister", host_token) // register + keepalive
				&& std::exchange(registered_token, host_token) != host_token && native_party::is_enabled())
			{
				ipc::flush_presence();
			}
		}
	}

	std::string get_local_ip()
	{
		std::string ip;
		const SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (sock != INVALID_SOCKET)
		{
			sockaddr_in target{};
			target.sin_family = AF_INET;
			target.sin_port = htons(53);
			inet_pton(AF_INET, "8.8.8.8", &target.sin_addr);

			if (connect(sock, reinterpret_cast<sockaddr*>(&target), sizeof(target)) == 0)
			{
				sockaddr_in local{};
				int length = sizeof(local);
				if (getsockname(sock, reinterpret_cast<sockaddr*>(&local), &length) == 0)
				{
					char buffer[INET_ADDRSTRLEN]{};
					inet_ntop(AF_INET, &local.sin_addr, buffer, sizeof(buffer));
					ip = buffer;
				}
			}

			closesocket(sock);
		}

		return ip;
	}

	// Presence offers this to every friend, so not at a level that wants an invite.
	std::string current_token()
	{
		return is_hosting() && is_open_to_friends() ? host_token : std::string{};
	}

	bool can_offer()
	{
		if (!native_party::is_enabled())
		{
			return is_hosting();
		}

		if (is_hosting())
		{
			return party::get_client_count() - party::get_bot_count() < *game::mp::svs_numclients;
		}

		return native_party::is_leading_party() && !party_privacy::is_full()
			&& (native_party::is_menu_ready() || party_follow::is_on_dedicated_server());
	}

	std::string offered_token()
	{
		return can_offer() && registered_token == host_token ? host_token : std::string{};
	}

	bool accepts_join_requests()
	{
		if (native_party::is_enabled())
		{
			return offered_level() == level::invite_only && !offered_token().empty() && !party_follow::is_on_dedicated_server();
		}

		return is_hosting() && offered_level() >= level::invite_only;
	}

	bool can_open_to_friends()
	{
		return can_offer() && offered_level() == level::closed;
	}

	bool open_to_friends()
	{
		if (!can_offer())
		{
			return false;
		}

		// A repeated open-match must not re-run registration.
		if (offered_level() == level::closed)
		{
			if (native_party::is_enabled())
			{
				party_privacy::open_for_invite();
			}
			else
			{
				set_match_open(true);
				update_host_session();
			}
		}

		return offered_level() != level::closed;
	}

	std::string hosted_session_token()
	{
		return hosted_token;
	}

	std::string joined_session_token()
	{
		// The party may have taken us from there to another match.
		if (native_party::is_enabled() && party::get_target() != joined_host)
		{
			return {};
		}

		return joined_token;
	}

	void adopt_session(const std::string& token)
	{
		joined_token = token;
		joined_host = party::get_target();
		joined_token_deadline = std::chrono::steady_clock::now() + JOINED_TOKEN_GRACE;
	}

	bool is_hosting_match()
	{
		return is_hosting();
	}

	bool may_join(const game::netadr_s& from)
	{
		switch (offered_level())
		{
		case level::open:
			return true;
		case level::closed:
			return false;
		default:
			return is_authorized(from);
		}
	}

	std::string invite_token()
	{
		return host_token;
	}

	void apply_party_privacy()
	{
		if (offered_level() != level::closed)
		{
			upnp::ensure_mapped(); // retry a startup mapping the router was too slow for
		}

		update_host_session();
	}

	std::string get_host_endpoint()
	{
		// Gated on the token so the advertised endpoint and join-secret token agree.
		if (!is_joinable() || host_token.empty())
		{
			return {};
		}

		// Fallback priority when punching fails: public (port-forward) > VPN > LAN.
		if (!observed_public_endpoint.empty())
		{
			return observed_public_endpoint;
		}

		const auto& candidates = get_candidates();
		return !candidates.vpn.empty() ? candidates.vpn : candidates.lan;
	}

	void get_rendezvous(std::string& host, int& port)
	{
		host = rendezvous_ip ? rendezvous_ip->current.string : "master.cbservers.xyz";
		port = rendezvous_port ? atoi(rendezvous_port->current.string) : 20810;
	}

	bool on_self_connect(const game::netadr_s& target)
	{
		// Only a punched join can be resumed; a fallback or manual connect has nowhere else to go.
		if (!punch.joining || !punch.connected || punch.token.empty())
		{
			return false;
		}

		console::info("[nat] %s answered with our own xuid (hairpin to our own port); resuming punch\n",
			network::address_for_log(target).data());

		punch.rejected.push_back(target);
		std::erase_if(punch.candidates, [&](const game::netadr_s& candidate)
		{
			return network::are_addresses_equal(candidate, target);
		});

		if (network::are_addresses_equal(network::address_from_string(punch.fallback_address), target))
		{
			punch.fallback_address.clear();
		}

		// issue_connect adopted the host's token; we never actually joined.
		joined_token.clear();

		punch.connected = false;
		punch.active = true;
		punch.deadline = std::chrono::steady_clock::now() + 10s;
		send_punch_round(punch);
		return true;
	}

	void begin_join(const std::string& token, const std::string& fallback_address, path_callback on_path)
	{
		joined_token.clear(); // re-adopted in issue_connect once the join actually lands
		punch = punch_attempt{};
		punch.active = true;
		punch.joining = true;
		punch.token = token;
		punch.fallback_address = fallback_address;
		punch.on_path = std::move(on_path);
		punch.deadline = std::chrono::steady_clock::now() + 12s;
		punch.next_rendezvous_retry = std::chrono::steady_clock::now() + 1s;

		console::info("[nat] joining token=%s (fallback=%s)\n", for_log(token).data(),
			fallback_address.empty() ? "none" : network::address_for_log(fallback_address).data());
		send_punch_round(punch);
		send_to_rendezvous("privJoin", token);
	}

	void cancel_join()
	{
		if (punch.active && punch.joining)
		{
			punch = punch_attempt{};
		}
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (game::environment::is_sp() || game::environment::is_dedi())
			{
				return;
			}

			scheduler::once([]
			{
				rendezvous_ip = game::Dvar_RegisterString("rendezvousServerIP", "master.cbservers.xyz",
					game::DVAR_FLAG_NONE);
				rendezvous_port = game::Dvar_RegisterString("rendezvousServerPort", "20810",
					game::DVAR_FLAG_NONE);
				nat_open_dvar = game::Dvar_RegisterBool("nat_open", false, game::DVAR_FLAG_NONE);
				if (!native_party::is_enabled())
				{
					auto_open_dvar = game::Dvar_RegisterBool("nat_autoOpen", false, game::DVAR_FLAG_NONE);
				}

				game::netadr_s warm{};
				get_rendezvous_server(warm); // kick the async DNS resolve so first use hits the cache
			}, scheduler::pipeline::main);

			network::on("privRegisterAck", [](const game::netadr_s&, const std::string& data)
			{
				// The rendezvous reflects our observed public endpoint (STUN-style).
				if (const auto parsed = network::address_from_string(data);
					network::is_connectable_address(parsed))
				{
					observed_public_endpoint = network::address_to_string(parsed);
					upnp::on_public_endpoint(observed_public_endpoint);
				}
			});

			// privPeer payload: "<token> <cand1> <cand2> ..."
			network::on("privPeer", [](const game::netadr_s&, const std::string& data)
			{
				const auto fields = utils::string::split(data, ' ');
				if (fields.empty())
				{
					return;
				}

				const auto& token = fields[0];
				const std::vector<std::string> candidates(fields.begin() + 1, fields.end());

				if (punch.active && punch.joining && punch.token == token)
				{
					// Joiner: feed the host's candidates into our active attempt.
					feed_candidates(punch, candidates);
					send_punch_round(punch);
				}
				else if (!host_token.empty() && token == host_token)
				{
					// Host: punch toward the joiner so our NAT opens (no connect); merge if already punching.
					if (!host_punch.active)
					{
						host_punch = punch_attempt{};
						host_punch.active = true;
						host_punch.token = token;
					}
					host_punch.deadline = std::chrono::steady_clock::now() + 10s;
					feed_candidates(host_punch, candidates);
					send_punch_round(host_punch);
				}
			});

			network::on("privReject", [](const game::netadr_s&, const std::string& data)
			{
				console::warn("[nat] privReject: %s\n", data.data());
				if (punch.active && punch.joining)
				{
					// Session gone: fall straight to the direct path if we have one.
					punch.expired = data == "expired";
					const auto now = std::chrono::steady_clock::now();
					punch.deadline = native_party::is_enabled() ? std::min(punch.deadline, now + REFUSED_GRACE) : now;
				}
			});

			// Ack the observed source address, not the claimed one (symmetric NAT).
			network::on("punch", [](const game::netadr_s& from, const std::string& token)
			{
				const auto is_ours = !host_token.empty() && token == host_token;
				if (token.empty() || (!is_ours && token != punch.token))
				{
					network::send(from, "punchReject", token); // an ack would let a dropped token through
					return;
				}

				network::send(from, "punchAck", token);

				if (is_ours)
				{
					authorize_peer(from);
				}

				for (auto* attempt : {&punch, &host_punch})
				{
					if (attempt->active && attempt->token == token)
					{
						add_candidate(*attempt, from);
					}
				}
			});

			// Only changes the message: a stranger at one of the host's LAN addresses sends this too.
			network::on("punchReject", [](const game::netadr_s&, const std::string& token)
			{
				if (punch.active && punch.joining && punch.token == token)
				{
					punch.expired = true;
				}
			});

			network::on("punchAck", [](const game::netadr_s& from, const std::string& token)
			{
				if (host_punch.active && host_punch.token == token && !is_own_address(from))
				{
					host_punch.active = false;
					console::info("[nat] host path open to %s\n", network::address_for_log(from).data());
					return;
				}

				if (!punch.active || punch.token != token || punch.connected)
				{
					return;
				}

				// Candidates fed before the rendezvous reflected our endpoint slip past add_candidate.
				if (is_own_address(from) || is_rejected(punch, from))
				{
					console::info("[nat] ignoring punchAck from own address %s\n", network::address_for_log(from).data());
					return;
				}

				punch.connected = true;
				punch.active = false;

				const auto endpoint = network::address_to_string(from);
				console::info("[nat] direct path open to %s\n", network::address_for_log(endpoint).data());
				issue_connect(endpoint);
			});

			scheduler::loop(punch_frame, scheduler::pipeline::main, 250ms);

			// Host session register/keepalive/teardown, driven purely by game state.
			scheduler::loop(update_host_session, scheduler::pipeline::main, 5s);

			// Toggle whether the current private match is open to friends.
			command::add("nat_host", [](const command::params&)
			{
				if (native_party::is_enabled())
				{
					console::info("[nat] party privacy decides who can join, change it with MANAGE PARTY\n");
					return;
				}

				if (!is_hosting())
				{
					console::warn("[nat] not hosting a match; cannot open to friends\n");
					return;
				}

				set_match_open(!is_open_to_friends());
				console::info("[nat] match is now %s to friends\n", is_open_to_friends() ? "OPEN" : "CLOSED");

				// Mint the token and register with the rendezvous now instead of on the next 5s tick.
				update_host_session();
			});

			// Manual join for debugging.
			command::add("nat_join", [](const command::params& params)
			{
				if (params.size() < 2)
				{
					console::info("[nat] usage: nat_join <token>\n");
					return;
				}

				begin_join(params.get(1), {});
			});
		}
	};
}

REGISTER_COMPONENT(nat::component)
