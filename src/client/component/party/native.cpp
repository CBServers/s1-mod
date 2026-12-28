#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "component/command.hpp"
#include "component/console.hpp"
#include "component/nat.hpp"
#include "component/network.hpp"
#include "component/party.hpp"
#include "component/scheduler.hpp"
#include "component/toast.hpp"
#include "follow.hpp"
#include "lobby.hpp"
#include "native.hpp"
#include "privacy.hpp"
#include "relaunch.hpp"
#include "route.hpp"

#include "steam/steam.hpp"

#include <utils/cryptography.hpp>
#include <utils/hook.hpp>
#include <utils/string.hpp>

namespace native_party
{
	namespace
	{
		constexpr auto JOIN_FAILED_COMMAND = "pa_joinfailed\0"sv;
		constexpr auto JOIN_IDLE = 0;
		constexpr auto ANY_PARTY = '2';
		constexpr auto CHALLENGE_LENGTH = 8;
		constexpr auto TOKEN_LENGTH = 16;
		constexpr auto MEMBER_WAITING = 4;
		constexpr auto LOBBY_MAP = "mp_vlobby_room";

		constexpr auto REFUSED_CLOSED = 17;
		constexpr auto REFUSED_FULL = 25;

		constexpr auto LOBBY_TIMEOUT = 3min;
		constexpr auto INFO_TIMEOUT = 5s;
		constexpr auto ROUTE_TIMEOUT = 3s;
		constexpr auto RESEND_INTERVAL = 250ms;
		constexpr auto ROUTE_COOLDOWN = 1s;

		struct join_attempt
		{
			bool active = false;
			bool waiting_for_lobby = false; // our own menu is still loading
			bool left_match = false; // to ask again from the menu
			bool waiting_for_route = false; // the leader has answered, now it has to accept our address
			game::netadr_s host{};
			std::string token{}; // from an invite, "" when joining by address
			std::string fallback{};
			std::string challenge{};
			game::XSESSION_INFO session{};
			std::chrono::steady_clock::time_point deadline{};
			std::chrono::steady_clock::time_point next_send{};
		};

		// All state below is touched only on the main thread, so no locking is needed.
		join_attempt join{};
		int last_refusal{};

		utils::hook::detour join_failed_hook;
		utils::hook::detour send_reliable_hook;
		utils::hook::detour lost_host_hook;
		utils::hook::detour party_message_hook;
		utils::hook::detour msg_read_data_hook;

		template <typename T>
		std::string encode(const T& value)
		{
			return utils::cryptography::base64::encode(reinterpret_cast<const uint8_t*>(&value), sizeof(value));
		}

		template <typename T>
		std::optional<T> decode(const std::string& data)
		{
			const auto raw = utils::cryptography::base64::decode(data);
			if (raw.size() != sizeof(T))
			{
				return {};
			}

			T value{};
			std::memcpy(&value, raw.data(), sizeof(value));
			return value;
		}

		const char* get_refusal_text(const int reason)
		{
			switch (reason)
			{
			case 8:
				return "not the leader of a party";
			case 9:
				return "not taking members right now";
			case 10:
				return "Steam lobby check failed";
			case 11:
			case 12:
			case 13:
				return "leader is joining someone else";
			case 15:
				return "different game version or playlists, update both";
			case 16:
			case 18:
			case 19:
			case 21:
			case 22:
				return "broken request";
			case 17:
				return "party is closed, or needs an invite";
			case 23:
				return "joiner's playlists are too old";
			case 24:
				return "joiner's playlists are too new";
			case 25:
				return "party is full";
			case 37:
				return "the game is ending";
			case 38:
				return "leader is changing";
			case 40:
				return "password needed";
			case 41:
				return "wrong password";
			case 47:
				return "map packs missing";
			case 48:
				return "wait, Steam ticket still being checked";
			case 49:
			case 50:
				return "Steam ticket refused";
			case 51:
				return "skill levels too far apart";
			default:
				return "unknown";
			}
		}

		const char* get_join_state_text(const int state)
		{
			switch (state)
			{
			case JOIN_IDLE:
				return "idle";
			case 1:
				return "asking";
			case 2:
				return "asked, waiting for an answer";
			case 3:
				return "joining";
			case 4:
				return "sent own data, waiting for an answer";
			case 9:
			case 10:
				return "following";
			case 15:
				return "done";
			case 16:
				return "failed";
			default:
				return "busy";
			}
		}

		std::string endpoint_to_string(const unsigned char* data)
		{
			return utils::string::va("%u.%u.%u.%u:%u", data[0], data[1], data[2], data[3], data[4] | data[5] << 8);
		}

		void print_party(const char* name, const game::PartyData* party)
		{
			const auto* session = party->session;
			console::info("%s: active %i, in party %i, leader %i, members %i, session %s, slots %i+%i\n", name,
				party->party_systemActive, party->inParty, party->areWeHost, count_members(party),
				is_session_ready(party) ? "ready" : "not ready",
				session ? session->dyn.privateSlots : 0, session ? session->dyn.publicSlots : 0);

			for (const auto& member : party->partyMembers)
			{
				if (!member.status || !session)
				{
					continue;
				}

				const auto index = static_cast<int>(&member - party->partyMembers);
				auto address = session->dyn.users[index].addr;
				party_route::resolve(address);
				console::info("  %i%s: %.32s, id %llX, state %i, address %s (number %i)\n", index,
					index == party->currentHost.hostNum ? " (leader)" : "", member.gamertag, member.xuid, member.status,
					network::net_adr_to_string(address), address.addrHandleIndex);
			}
		}

		void print_status()
		{
			console::info("--- party status ---\n");
			print_party("private party", game::g_partyData);
			print_party("game lobby", game::Lobby_GetPartyData());

			const auto* join_info = game::g_partyAtomicJoinInfo.get();
			console::info("join: step %i (%s), type %i, last refusal %i%s%s\n", join_info->state,
				get_join_state_text(join_info->state), join_info->joinType, last_refusal, last_refusal ? ", " : "",
				last_refusal ? get_refusal_text(last_refusal) : "");
			console::info("privacy %s, %s\n", party_privacy::get_name(party_privacy::get_level()),
				party_privacy::is_full() ? "full" : "has room");
			console::info("online %i\n", game::dwIsNetOnline());

			const auto own = party_route::get_own_address();
			const std::string raw(reinterpret_cast<const char*>(own.addrBuff), sizeof(own.addrBuff));
			console::info("own address: %s\n", utils::string::dump_hex(raw, "").data());
			console::info("own address: first local %s, public %s, flag %u\n", endpoint_to_string(own.addrBuff).data(),
				endpoint_to_string(&own.addrBuff[30]).data(), own.addrBuff[36]);
		}

		std::optional<int> read_refusal(const game::msg_t* message, const int offset)
		{
			int reason{};
			if (!message || !message->data || offset < 0 || offset + static_cast<int>(sizeof(reason)) > message->cursize)
			{
				return {};
			}

			std::memcpy(&reason, message->data + offset, sizeof(reason));
			return reason;
		}

		int64_t join_failed_stub(game::PartyData* party, void* client, const game::netadr_s* from, game::msg_t* message)
		{
			// Strangers can send this too, so only believe it while we are joining.
			const auto reason = read_refusal(message, message ? message->readcount : 0);
			if (reason && game::g_partyAtomicJoinInfo->state != JOIN_IDLE)
			{
				last_refusal = *reason;
				console::warn("[party] %s refused the join: reason %i, %s\n", network::net_adr_to_string(*from), *reason,
					get_refusal_text(*reason));
			}

			return join_failed_hook.invoke<int64_t>(party, client, from, message);
		}

		int64_t send_reliable_stub(const game::netadr_s* address, game::msg_t* message, const int socket)
		{
			// The party's number, the command and then the reason.
			const auto reason = read_refusal(message, static_cast<int>(JOIN_FAILED_COMMAND.size()) + 1);
			if (reason && std::string_view(message->data + 1, JOIN_FAILED_COMMAND.size()) == JOIN_FAILED_COMMAND)
			{
				static std::chrono::steady_clock::time_point last_print{};
				const auto now = std::chrono::steady_clock::now();
				if (now - last_print > 1s)
				{
					last_print = now;
					console::info("[party] refused %s: reason %i, %s\n", network::net_adr_to_string(*address), *reason,
						get_refusal_text(*reason));
				}
			}

			return send_reliable_hook.invoke<int64_t>(address, message, socket);
		}

		// The engine would hand the party to another member here, which our addresses can't follow yet.
		int64_t lost_host_stub(game::PartyData* party, void* client)
		{
			if (party != game::g_partyData)
			{
				return lost_host_hook.invoke<int64_t>(party, client);
			}

			console::info("[party] lost the leader, the party is over\n");
			game::PartyAtomic_CancelForParty(game::g_partyAtomicJoinInfo, party);
			return game::PartyClient_EndParty(party, client, "@XBOXLIVE_PARTYENDED", 0, 1);
		}

		bool is_member(const game::netadr_s& address)
		{
			const auto* party = game::g_partyData.get();
			const auto index = find_member(party, address);
			return index >= 0 && party->partyMembers[index].status >= MEMBER_WAITING;
		}

		// The engine lets anyone in who knows the session, and one who joined before still does.
		bool refuse_join(const game::PartyData* party, const std::string_view& command, const game::netadr_s& from)
		{
			const auto asks = command == "pa_joinrequest";
			if ((!asks && command != "pa_memberjoin") || !party->inParty || !party->areWeHost)
			{
				return false;
			}

			auto reason = 0;
			if (party != game::g_partyData)
			{
				// Only the party comes along into its leader's lobby.
				reason = is_member(from) ? 0 : REFUSED_CLOSED;
			}
			else if (asks || !is_member(from))
			{
				// Whoever asks again has restarted, and gets in by the same rules as anyone.
				reason = !nat::may_join(from) ? REFUSED_CLOSED : party_privacy::is_full() && !is_member(from) ? REFUSED_FULL : 0;
			}

			if (reason)
			{
				game::PartyHost_RefuseJoin(party, &from, reason);
			}

			return reason != 0;
		}

		// Party messages start with the party's number, and the engine reads them from anyone.
		uint64_t party_message_stub(game::PartyData* party, const char* command, const uint64_t client,
		                            const game::netadr_s* from, game::msg_t* message)
		{
			const auto is_party_message = command && *command >= '0' && *command <= '9' && from && from->type == game::NA_IP;
			if (is_party_message && !party_route::is_route_handle(from->addrHandleIndex))
			{
				return true;
			}

			// Joins go to whatever is open. Leave them to the party, which brings the player into the lobby itself.
			if (is_party_message && *command == ANY_PARTY && party != game::g_partyData && is_leading_party())
			{
				return false;
			}

			const auto is_for_party = is_party_message && (*command == ANY_PARTY || *command - '0' == party->partyId);
			if (is_for_party && refuse_join(party, utils::string::to_lower(command + 1), *from))
			{
				return true;
			}

			if (is_party_message && party == game::g_partyData && is_leading_party() && _stricmp(command + 1, "pa_joinrequest") == 0)
			{
				party_lobby::forget_old_member(party, *from);
			}

			if (is_party_message && party_lobby::handle_message(party, command, *from))
			{
				return true;
			}

			return party_message_hook.invoke<uint64_t>(party, command, client, from, message);
		}

		// A message cut short makes the engine copy a length of -1 over its stack.
		uint64_t msg_read_data_stub(game::msg_t* message, void* data, const int size)
		{
			if (size < 0)
			{
				message->overflowed = 1;
				return 0;
			}

			return msg_read_data_hook.invoke<uint64_t>(message, data, size);
		}

		bool is_in_match()
		{
			return game::CL_IsCgameInitialized() && !game::VirtualLobby_Loaded();
		}

		// Only the menus start a new party after ours has ended, and without any the match would leave to the title screen.
		void replace_ended_party()
		{
			if (is_in_match() && !game::SV_Loaded() && !game::g_partyData->inParty)
			{
				start_own_party();
			}
		}

		void stop_join(std::string reason)
		{
			join = {};
			console::warn("[party] join failed: %s\n", reason.data());

			reason.front() = static_cast<char>(std::toupper(reason.front()));
			toast::show("PARTY", "Could not join", reason);
		}

		void send_join_request()
		{
			join.next_send = std::chrono::steady_clock::now() + RESEND_INTERVAL;
			if (!join.token.empty())
			{
				// Shows the leader that we were given the token.
				network::send(join.host, "punch", join.token);
			}

			if (join.waiting_for_route)
			{
				network::send(join.host, "partyRoute", join.challenge + " " + encode(party_route::get_own_address()));
			}
			else
			{
				network::send(join.host, "getInfo", join.challenge);
			}
		}

		void wait_for_lobby(const game::netadr_s& host, const std::string& token, const std::string& fallback)
		{
			nat::cancel_join();
			join = {};
			join.active = true;
			join.host = host;
			join.token = token;
			join.fallback = fallback;
			join.waiting_for_lobby = true;
			join.deadline = std::chrono::steady_clock::now() + LOBBY_TIMEOUT;
		}

		// The leader decides between the party and a match, so the question can be asked from a match too.
		bool can_ask()
		{
			return is_menu_ready() || (is_in_match() && !join.left_match);
		}

		void ask_for_party(const game::netadr_s& host, const std::string& token, const std::string& fallback)
		{
			if (!is_menu_ready() && !is_in_match())
			{
				wait_for_lobby(host, token, fallback); // a map is loading
				return;
			}

			if (is_engine_joining())
			{
				stop_join("the game is joining someone else");
				return;
			}

			join = {};
			join.active = true;
			join.host = host;
			join.token = token;
			join.fallback = fallback;
			join.challenge = utils::cryptography::random::get_challenge();
			join.deadline = std::chrono::steady_clock::now() + INFO_TIMEOUT;

			console::info("[party] asking %s for its party\n", network::net_adr_to_string(host));
			send_join_request();
		}

		// An invite first needs a way to the leader, an address is one.
		void start_waiting_join()
		{
			const auto attempt = std::exchange(join, {});
			if (attempt.token.empty())
			{
				ask_for_party(attempt.host, {}, {});
				return;
			}

			if (attempt.token == nat::invite_token())
			{
				stop_join("that is your own invite");
				return;
			}

			nat::begin_join(attempt.token, attempt.fallback, [=](const game::netadr_s& host)
			{
				ask_for_party(host, attempt.token, attempt.fallback);
			});
		}

		void join_frame()
		{
			static auto last_state = JOIN_IDLE;
			const auto state = game::g_partyAtomicJoinInfo->state;
			if (state != last_state)
			{
				console::info("[party] join step %i -> %i (%s)\n", last_state, state, get_join_state_text(state));
				last_state = state;
			}

			if (!join.active)
			{
				return;
			}

			const auto now = std::chrono::steady_clock::now();
			if (join.waiting_for_lobby && can_ask())
			{
				start_waiting_join();
			}
			else if (now >= join.deadline)
			{
				stop_join(join.waiting_for_lobby ? "the lobby did not finish loading"
					: join.waiting_for_route ? "the leader did not accept our address" : "no answer from that address");
			}
			else if (join.waiting_for_lobby)
			{
				return;
			}
			else if (now >= join.next_send)
			{
				send_join_request();
			}
		}

		bool accept_route(const game::netadr_s& from, const game::XNADDR& address)
		{
			const auto known = party_route::find_endpoint(address);
			if (known && *known == from)
			{
				return true;
			}

			// Nobody takes over the address of someone who is already in.
			const auto is_taken = std::ranges::any_of(game::g_partyData->partyMembers, [&](const game::PartyMember& member)
			{
				return member.status != 0 && member.xnaddr == address;
			});
			if (is_taken)
			{
				return false;
			}

			static std::unordered_map<unsigned int, std::chrono::steady_clock::time_point> last_change;
			const auto now = std::chrono::steady_clock::now();
			std::erase_if(last_change, [now](const auto& entry)
			{
				return now - entry.second > ROUTE_COOLDOWN;
			});

			if (!last_change.try_emplace(from.addr, now).second)
			{
				return false;
			}

			party_route::add(address, from);
			console::info("[party] %s may join our party\n", network::net_adr_to_string(from));
			return true;
		}

		void begin_join(const game::netadr_s& host, const std::string& token, const std::string& fallback)
		{
			if (is_engine_joining())
			{
				stop_join(utils::string::va("not ready to join yet (join step %i)", game::g_partyAtomicJoinInfo->state));
				return;
			}

			wait_for_lobby(host, token, fallback);
			if (!can_ask())
			{
				console::info("[party] joining once the lobby is loaded\n");
			}
		}

		// The leader may be gone or somewhere else by the time we are back in the menu, so ask again then.
		void leave_match_and_join()
		{
			const auto attempt = std::exchange(join, {});
			console::info("[party] leaving the match to join %s\n", network::net_adr_to_string(attempt.host));

			wait_for_lobby(attempt.host, attempt.token, attempt.fallback);
			join.left_match = true;
			party_follow::leave_match();
		}

		// A leader who hosts a match takes us into it, not into the party.
		void join_match()
		{
			// Our own server may be in the middle of a frame, and connecting would free its world under it.
			if (nat::is_hosting_match())
			{
				leave_match_and_join();
				return;
			}

			const auto attempt = std::exchange(join, {});
			console::info("[party] %s is in a match, joining it\n", network::net_adr_to_string(attempt.host));

			party::connect(attempt.host);
			if (!attempt.token.empty())
			{
				nat::adopt_session(attempt.token);
			}
		}

		// Released versions have no parties, but they confirm every token, and their menu runs a server too.
		bool is_released_match(const utils::info_string& info)
		{
			return !join.token.empty() && info.get("parties").empty() && info.get("sv_running") == "1"
				&& info.get("mapname") != LOBBY_MAP;
		}
	}

	bool is_enabled()
	{
		return game::environment::is_mp();
	}

	bool is_session_ready(const game::PartyData* party)
	{
		return party->session && party->session->dyn.sessionHandle && party->session->dyn.keysGenerated;
	}

	bool is_leading_party()
	{
		const auto* party = game::g_partyData.get();
		return party->inParty && party->areWeHost && is_session_ready(party);
	}

	std::string get_party_id()
	{
		const auto* party = game::g_partyData.get();
		if (!party->inParty || !party->session)
		{
			return {};
		}

		// The key next to it stays between us and the members.
		const auto& session_id = party->session->dyn.sessionInfo.sessionID;
		const std::string id(reinterpret_cast<const char*>(&session_id), sizeof(session_id));
		if (id.find_first_not_of('\0') == std::string::npos)
		{
			return {};
		}

		return utils::string::va("P%08X", utils::cryptography::jenkins_one_at_a_time::compute(id));
	}

	int count_members(const game::PartyData* party)
	{
		return static_cast<int>(std::ranges::count_if(party->partyMembers, [](const game::PartyMember& member)
		{
			return member.status != 0;
		}));
	}

	int find_member(const game::PartyData* party, const game::netadr_s& address)
	{
		auto from = address;
		return party->session ? game::SV_FindReconnectSlotByAddress(const_cast<game::PartyData*>(party), &from) : -1;
	}

	void send_to_party(const std::string& command, const std::string& data)
	{
		const auto* party = game::g_partyData.get();
		const auto is_leader = is_leading_party();
		if (!is_leader && (!party->inParty || party->areWeHost || !party->session))
		{
			return;
		}

		for (auto i = 0; i < static_cast<int>(std::size(party->partyMembers)); ++i)
		{
			const auto is_recipient = (i != party->currentHost.hostNum) == is_leader;
			auto address = party->session->dyn.users[i].addr;
			if (is_recipient && party->partyMembers[i].status && address.type == game::NA_IP && party_route::resolve(address))
			{
				network::send(address, command, data);
			}
		}
	}

	bool is_menu_ready()
	{
		if (game::Live_SyncOnlineDataFlags(0) || !game::dwIsNetOnline())
		{
			return false;
		}

		if (game::Com_GetCurrentCoDPlayMode() == game::CODPLAYMODE_CORE)
		{
			return game::VirtualLobby_Loaded() && game::CL_IsCgameInitialized();
		}

		// Exo Zombies and Exo Survival have no lobby map behind their menus.
		return *game::mp::connectionState == game::CA_DISCONNECTED && !game::SV_Loaded() && game::g_partyData->inParty;
	}

	bool is_token(const std::string& text)
	{
		return text.size() == TOKEN_LENGTH && text.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
	}

	bool is_engine_joining()
	{
		return game::g_partyAtomicJoinInfo->state != JOIN_IDLE;
	}

	bool is_joining()
	{
		return join.active || is_engine_joining();
	}

	bool may_enter(const game::netadr_s& from)
	{
		if (!is_enabled() || from.type != game::NA_IP || nat::may_join(from) || is_member(from))
		{
			return true;
		}

		for (auto i = 0; i < *game::mp::svs_numclients; ++i)
		{
			const auto& header = game::mp::svs_clients[i].header;
			if (header.state > 0 && network::are_addresses_equal(header.netchan.remoteAddress, from))
			{
				return true;
			}
		}

		return false;
	}

	void join_for_launcher(const std::string& token, const std::string& address)
	{
		if (!token.empty())
		{
			if (is_token(token))
			{
				begin_join({}, token, address);
			}
			else
			{
				stop_join("the invite is broken");
			}
			return;
		}

		const auto leader = network::address_from_string(address);
		if (network::is_connectable_address(leader))
		{
			begin_join(leader, {}, {});
		}
	}

	const char* get_last_refusal()
	{
		return last_refusal ? get_refusal_text(last_refusal) : "no answer";
	}

	void clear_last_refusal()
	{
		last_refusal = 0;
	}

	void add_session_info(const game::netadr_s& target, utils::info_string& info)
	{
		if (!is_enabled())
		{
			return;
		}

		info.set("parties", "1");
		if (!network::is_connectable_address(target))
		{
			return;
		}

		if (nat::is_hosting_match())
		{
			if (may_enter(target))
			{
				info.set("partyMatch", "1");
				info.set("matchId", get_party_id());
			}
			return;
		}

		if (!nat::may_join(target) || !is_leading_party())
		{
			return;
		}

		if (party_privacy::is_full() && !is_member(target))
		{
			info.set("partyFull", "1");
			return;
		}

		info.set("partySession", encode(game::g_partyData->session->dyn.sessionInfo));
	}

	void cancel_join()
	{
		join = {};
	}

	bool handle_info_response(const game::netadr_s& target, const utils::info_string& info)
	{
		if (!join.active || join.waiting_for_lobby || join.host != target || info.get("challenge") != join.challenge)
		{
			return false;
		}

		if (join.waiting_for_route)
		{
			return true;
		}

		const auto session = decode<game::XSESSION_INFO>(info.get("partySession"));
		const auto is_match = info.get("partyMatch") == "1" || is_released_match(info);
		if (info.get("gamename") != "S1"s || std::atoi(info.get("protocol").data()) != PROTOCOL)
		{
			stop_join("the other game runs a different version");
		}
		else if (info.get("xuid") == utils::string::va("%llX", steam::SteamUser()->GetSteamID().bits))
		{
			if (nat::on_self_connect(target))
			{
				join = {};
				return true;
			}

			stop_join("that is your own game");
		}
		else if (info.get("partyFull") == "1")
		{
			stop_join("the party is full");
		}
		else if (!session && !is_match)
		{
			stop_join("the party is closed, or you need a new invite");
		}
		else if (std::atoi(info.get("playmode").data()) != game::Com_GetCurrentCoDPlayMode())
		{
			if (is_in_match())
			{
				leave_match_and_join(); // the question is a menu
			}
			else if (party_relaunch::ask(target, std::atoi(info.get("playmode").data()), join.token))
			{
				join = {};
			}
			else
			{
				stop_join("the other player is in a different mode");
			}
		}
		else if (is_match)
		{
			join_match();
		}
		else if (session->hostAddress == game::XNADDR{} || session->hostAddress == party_route::get_own_address())
		{
			stop_join("both games have the same network address");
		}
		else if (is_in_match())
		{
			leave_match_and_join();
		}
		else
		{
			join.waiting_for_route = true;
			join.session = *session;
			join.deadline = std::chrono::steady_clock::now() + ROUTE_TIMEOUT;
			send_join_request();
		}

		return true;
	}

	void leave_on_quit()
	{
		if (!is_enabled())
		{
			return;
		}

		const auto say_goodbye = [](game::PartyData* party)
		{
			if (party->inParty && party->session && count_members(party) > 1)
			{
				game::Party_StopPartyInternal(party, 1);
			}
		};

		// A sleeping lobby is in a match, and the server tells its players itself.
		auto* lobby = game::Lobby_GetPartyData();
		if (lobby->party_systemActive)
		{
			say_goodbye(lobby);
		}

		say_goodbye(game::g_partyData);
	}

	void start_own_party()
	{
		if (is_enabled() && !game::g_partyData->inParty && !is_joining())
		{
			command::execute("xstartprivateparty", true);
		}
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (!is_enabled())
			{
				return;
			}

			join_failed_hook.create(0x140221650, join_failed_stub);
			send_reliable_hook.create(game::NET_SendReliable, send_reliable_stub);

			command::add("party_status", print_status);

			lost_host_hook.create(0x14021E240, lost_host_stub);
			party_message_hook.create(0x140224000, party_message_stub);
			msg_read_data_hook.create(0x1403D4900, msg_read_data_stub);

			// partyRoute payload: "<challenge> <address>"
			network::on("partyRoute", [](const game::netadr_s& from, const std::string& data)
			{
				const auto fields = utils::string::split(data, ' ');
				if (fields.size() != 2 || fields[0].size() != CHALLENGE_LENGTH || !network::is_connectable_address(from)
					|| !is_leading_party() || !nat::may_join(from))
				{
					return;
				}

				const auto address = decode<game::XNADDR>(fields[1]);
				if (address && *address != game::XNADDR{} && *address != party_route::get_own_address() && accept_route(from, *address))
				{
					network::send(from, "partyRouteAck", fields[0]);
				}
			});

			network::on("partyRouteAck", [](const game::netadr_s& from, const std::string& data)
			{
				if (!join.active || !join.waiting_for_route || join.host != from || data != join.challenge)
				{
					return;
				}

				const auto session = join.session;
				join = {};
				last_refusal = 0;

				console::info("[party] joining the party at %s\n", network::net_adr_to_string(from));
				party_route::add(session.hostAddress, from);
				game::PartyAtomic_AcceptInviteMP(0, &session, 1);
			});

			scheduler::loop(join_frame, scheduler::pipeline::main);
			scheduler::loop(replace_ended_party, scheduler::pipeline::main);

			command::add("party_join", [](const command::params& params)
			{
				if (params.size() < 2)
				{
					console::info("[party] usage: party_join <invite, or ip:port of an open party>\n");
					return;
				}

				const std::string target = params.get(1);
				if (is_token(target))
				{
					begin_join({}, target, {});
					return;
				}

				const auto host = network::address_from_string(target);
				if (!network::is_connectable_address(host))
				{
					console::warn("[party] that is neither an invite nor an ip:port\n");
					return;
				}

				begin_join(host, {}, {});
			});
		}
	};
}

REGISTER_COMPONENT(native_party::component)
