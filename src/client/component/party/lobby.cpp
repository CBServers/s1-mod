#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"
#include "game/dvars.hpp"

#include "component/command.hpp"
#include "component/console.hpp"
#include "component/network.hpp"
#include "component/party.hpp"
#include "component/scheduler.hpp"
#include "component/toast.hpp"
#include "lobby.hpp"
#include "native.hpp"

#include "steam/steam.hpp"

#include <utils/hook.hpp>
#include <utils/string.hpp>

namespace party_lobby
{
	namespace
	{
		constexpr auto JOIN_TYPE_FOLLOW = 3;
		constexpr auto ENTER_LOBBY = 0;
		constexpr auto MAX_NAME_LENGTH = 64;
		constexpr auto MEMBER_WAITING = 4;
		constexpr auto MEMBER_PRESENT = 5;
		constexpr auto MEMBER_TIMEOUT = 120'000; // ms, a member may be loading a map, and its sleeping party speaks every 36 s

		constexpr auto RETRY_DELAY = 10s;
		constexpr auto NOTICE_INTERVAL = 5min;

		constexpr auto MAX_PLAYLISTS = 100;
		constexpr auto TASK_DONE = 1;

		constexpr auto LOBBY_STATE_MASK = 0x7C;
		constexpr auto LOBBY_STATE_WAITING = 0x4;
		constexpr auto LOBBY_STATE_TEAMS_MADE = 0x20;

		std::chrono::steady_clock::time_point next_follow{};
		bool playlist_wants_one_team = false;

		utils::hook::detour bring_members_to_lobby_hook;
		utils::hook::detour lost_lobby_member_hook;
		utils::hook::detour join_ended_hook;
		utils::hook::detour takes_members_asleep_hook;
		utils::hook::detour parse_playlists_hook;
		utils::hook::detour apply_playlist_rules_hook;
		utils::hook::detour get_lobby_team_hook;
		utils::hook::detour finish_public_session_hook;
		utils::hook::detour is_series_over_hook;

		// The leader keeps asking, so the same notice would come back every second.
		void show_notice(const std::string& title, const std::string& body)
		{
			static std::unordered_map<std::string, std::chrono::steady_clock::time_point> shown;
			const auto now = std::chrono::steady_clock::now();
			std::erase_if(shown, [now](const auto& entry)
			{
				return now - entry.second > NOTICE_INTERVAL;
			});

			if (shown.try_emplace(title + '\n' + body, now).second)
			{
				console::info("[party] %s. %s\n", title.data(), body.data());
				toast::show("PARTY", title, body);
			}
		}

		bool has_map(const std::string& name)
		{
			const auto is_valid = !name.empty() && name.size() <= MAX_NAME_LENGTH && std::ranges::all_of(name, [](const char c)
			{
				return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-';
			});
			return is_valid && game::SV_MapExists(name.data());
		}

		// The combat training lobby is a public one, and a connect to a server opens none.
		bool is_combat_training_open()
		{
			return dvars::get_dvar_bool("inpubliclobby") && !party::is_connecting();
		}

		// Only while the leader stands in the lobby: a match has put it to sleep.
		bool is_own_lobby_open()
		{
			const auto* lobby = game::Lobby_GetPartyData();
			return lobby->party_systemActive && lobby->inParty && lobby->areWeHost && native_party::is_session_ready(lobby)
				&& (dvars::get_dvar_bool("xblive_privatematch") || is_combat_training_open()) && !dvars::get_dvar_bool("practiceroundgame")
				&& native_party::is_menu_ready();
		}

		void bring_member(const int index)
		{
			auto* party = game::g_partyData.get();
			const auto* lobby = game::Lobby_GetPartyData();
			const auto& session = lobby->session->dyn;

			const auto sequence = (party->followSequence + 1) % 255;

			char buffer[512]{};
			game::msg_t message{};
			game::MSG_Init(&message, buffer, sizeof(buffer));
			game::MSG_WriteString(&message, "1pa_presence");
			game::MSG_WriteByte(&message, ENTER_LOBBY);
			game::MSG_WriteByte(&message, game::Com_GetCurrentCoDPlayMode());
			game::MSG_WriteBits(&message, sequence, 8);
			game::MSG_WriteData(&message, &session.sessionInfo, sizeof(session.sessionInfo));
			game::MSG_WriteByte(&message, session.publicSlots);
			game::MSG_WriteByte(&message, session.privateSlots);
			game::MSG_WriteBit(&message, game::Session_IsWithoutMatchmaking(lobby->session));

			const auto& address = party->session->dyn.users[index].addr;
			if (native_party::find_member(lobby, address) >= 0)
			{
				game::NET_SendReliable(&address, &message, game::NS_SERVER);
			}
			else if (!game::PartyHost_ReserveLobbySlot(0, steam::SteamUser()->GetSteamID().bits, index, &message))
			{
				const auto& name = party->partyMembers[index].gamertag;
				show_notice("No room for " + toast::sanitize_name({name, strnlen(name, sizeof(name))}),
					"The lobby is full, they stay in the party");
				return;
			}

			// Members skip numbers they have passed, so one that was never sent must not count.
			party->followSequence = sequence;
		}

		// The engine would ask everyone once, whatever they do, and stop with an error when they don't fit.
		void bring_members_to_lobby_stub(int)
		{
		}

		// The engine takes a player who drops out of the lobby for one who left the party.
		void lost_lobby_member_stub(const unsigned int controller, const uint64_t xuid, const int force, const int notify)
		{
			if (force)
			{
				lost_lobby_member_hook.invoke<void>(controller, xuid, force, notify);
			}
		}

		// Failing to follow would end the party too, an ordinary join only cleans up.
		int64_t join_ended_stub(game::PartyAtomicJoinInfo* join_info)
		{
			if (join_info->joinType == JOIN_TYPE_FOLLOW)
			{
				join_info->joinType = 0;
				next_follow = std::chrono::steady_clock::now() + RETRY_DELAY;
				show_notice("Could not follow the leader", native_party::get_last_refusal());
			}

			return join_ended_hook.invoke<int64_t>(join_info);
		}

		// The party sleeps while its leader is in a lobby or a match, and would refuse new members.
		int64_t takes_members_asleep_stub(game::PartyData* party)
		{
			if (party == game::g_partyData && !party->party_systemActive && native_party::is_leading_party())
			{
				return 1;
			}

			return takes_members_asleep_hook.invoke<int64_t>(party);
		}

		bool is_party_asleep()
		{
			return native_party::is_leading_party() && !game::g_partyData->party_systemActive;
		}

		// Playlists limit a party to half of the match, or to one player, and a larger one finds them locked.
		void parse_playlists_stub(const char* data)
		{
			parse_playlists_hook.invoke<void>(data);

			for (auto i = 0; i < MAX_PLAYLISTS; ++i)
			{
				// Only the practice playlist limits human players, and it takes no parties.
				auto& playlist = game::playlists[i];
				if (!playlist.maxHumanPlayers)
				{
					playlist.maxParty = std::max(playlist.maxParty, playlist.maxPlayers);
				}
			}
		}

		bool is_leading_others_in_combat_training()
		{
			return is_combat_training_open() && game::Com_GetCurrentCoDPlayMode() == game::CODPLAYMODE_CORE
				&& native_party::is_leading_party() && native_party::count_members(game::g_partyData) > 1;
		}

		// Teams have to be even at the start, bots don't count, so a party alone would wait forever.
		void keep_party_on_one_team()
		{
			static auto is_forced = false;
			const auto force = is_leading_others_in_combat_training() && dvars::get_dvar_bool("party_teambased");
			const auto* dvar = game::Dvar_FindVar("party_playersCoop");
			if (!dvar || (!force && !is_forced))
			{
				return;
			}

			is_forced = force;
			const auto one_team = force || playlist_wants_one_team;
			if (dvar->current.enabled == one_team)
			{
				return;
			}

			game::Dvar_SetBool(dvar, one_team);

			auto* lobby = game::Lobby_GetPartyData();
			if ((lobby->flags & LOBBY_STATE_MASK) == LOBBY_STATE_TEAMS_MADE)
			{
				lobby->flags = (lobby->flags & ~LOBBY_STATE_MASK) | LOBBY_STATE_WAITING;
			}
		}

		// The rules take back the one team and the leader's Start, and a member would see that more players are needed.
		void apply_playlist_rules_stub(const unsigned int controller, const int entry)
		{
			const auto* lobby = game::Lobby_GetPartyData();
			const auto is_starting = is_leading_others_in_combat_training() && lobby->inParty && lobby->areWeHost && lobby->startTime;
			const auto is_member = lobby->inParty && !lobby->areWeHost;

			apply_playlist_rules_hook.invoke<void>(controller, entry);

			playlist_wants_one_team = dvars::get_dvar_bool("party_playersCoop");
			keep_party_on_one_team();

			const auto* min_players = game::Dvar_FindVar("party_minplayers");
			if ((is_starting || is_member) && min_players)
			{
				game::Dvar_SetInt(min_players, 1);
			}
		}

		// Who joins the running match isn't in its lobby, and the scripts would put them on the smaller team.
		int get_lobby_team_stub(const unsigned char client)
		{
			const auto team = get_lobby_team_hook.invoke<int>(client);
			if (team || !client || game::Com_GetCurrentCoDPlayMode() != game::CODPLAYMODE_CORE
				|| game::mp::svs_clients[client].header.netchan.remoteAddress.type == game::NA_BOT)
			{
				return team;
			}

			return get_lobby_team_hook.invoke<int>(static_cast<unsigned char>(0));
		}

		// Our matchmaking gives a public lobby no session ID, and members ignore the start of a match without one.
		int finish_public_session_stub(game::SessionTask* task, unsigned int* error)
		{
			const auto result = finish_public_session_hook.invoke<int>(task, error);
			if (result == TASK_DONE)
			{
				auto& info = task->info->session->dyn.sessionInfo;
				game::dwCreateSessionKey(&info.sessionID, &info.keyExchangeKey);
				game::dwRegisterSessionKey(&info.sessionID, &info.keyExchangeKey);
			}

			return result;
		}

		// A won series closes the public lobby after the match, and its members would wait in the match until they time out.
		char is_series_over_stub()
		{
			if (is_hosting_others() || (native_party::is_leading_party() && native_party::count_members(game::g_partyData) > 1))
			{
				return 0;
			}

			return is_series_over_hook.invoke<char>();
		}

		// partyLobby payload: "<open> <game mode> <mod>". Sent during a match too: the engine's own sign of life comes too rarely.
		void offer_lobby()
		{
			if (!is_party_asleep())
			{
				return;
			}

			const auto* party = game::g_partyData.get();
			const std::string offer = utils::string::va("%i %i %s", is_own_lobby_open(), game::Com_GetCurrentCoDPlayMode(),
				dvars::get_dvar_string("fs_game").data());
			for (auto i = 0; i < static_cast<int>(std::size(party->partyMembers)); ++i)
			{
				const auto& address = party->session->dyn.users[i].addr;
				if (party->partyMembers[i].status && address.type == game::NA_IP)
				{
					network::send(address, "partyLobby", offer);
				}
			}
		}

		void handle_offer(const game::netadr_s& from, const std::string& data)
		{
			auto* party = game::g_partyData.get();
			if (!party->party_systemActive || !party->session || party->areWeHost || !game::PartyClient_IsFromHost(party, &from))
			{
				return;
			}

			// The leader's party sleeps, and the member would give up on it after 25 seconds.
			game::PartyClient_HeardFromHost(party, &party->currentHost);

			const auto mode_start = data.find(' ');
			const auto mod_start = mode_start == std::string::npos ? mode_start : data.find(' ', mode_start + 1);
			if (mod_start == std::string::npos || data.size() > mod_start + 1 + MAX_NAME_LENGTH || data[0] != '1')
			{
				return;
			}

			if (std::atoi(data.data() + mode_start) != game::Com_GetCurrentCoDPlayMode() || !native_party::is_menu_ready()
				|| native_party::is_joining() || std::chrono::steady_clock::now() < next_follow)
			{
				return;
			}

			const auto mod = data.substr(mod_start + 1);
			if (utils::string::to_lower(mod) != utils::string::to_lower(dvars::get_dvar_string("fs_game")))
			{
				show_notice(mod.empty() ? "The leader plays without a mod" : "The leader plays the mod " + toast::sanitize_name(mod),
					mod.empty() ? "Unload yours to join in" : "Load it to join in");
				return;
			}

			native_party::clear_last_refusal();
			network::send(from, "partyFollow", {});
		}

		// The engine only drops silent members while the party is awake.
		void drop_silent_members()
		{
			if (!is_party_asleep())
			{
				return;
			}

			auto* party = game::g_partyData.get();
			const auto now = game::Sys_Milliseconds();
			for (auto i = 0; i < static_cast<int>(std::size(party->partyMembers)); ++i)
			{
				const auto& member = party->partyMembers[i];
				if (i != party->currentHost.hostNum && member.status >= MEMBER_WAITING && now - member.lastHeardTime > MEMBER_TIMEOUT)
				{
					console::info("[party] %.32s is gone\n", member.gamertag);
					game::Party_RemoveMember(party, static_cast<uint8_t>(i), 0, "timedOut");
				}
			}
		}

		// A sleeping party leaves a new member waiting, and only those present get its keepalive.
		void heard_from_member(game::PartyData* party, const game::netadr_s& from)
		{
			const auto index = native_party::find_member(party, from);
			if (index < 0)
			{
				return;
			}

			auto& member = party->partyMembers[index];
			member.lastHeardTime = game::Sys_Milliseconds();
			if (member.status == MEMBER_WAITING && !party->party_systemActive)
			{
				member.status = MEMBER_PRESENT;
			}
		}

		// The leader sends the lobby's map ahead of the start, so say early that it is missing.
		void check_lobby_map()
		{
			static std::string checked_map;
			const auto* lobby = game::Lobby_GetPartyData();
			if (!lobby->party_systemActive || !lobby->inParty || lobby->areWeHost)
			{
				checked_map.clear();
				return;
			}

			const auto map = dvars::get_dvar_string("ui_mapname");
			if (map == checked_map)
			{
				return;
			}

			checked_map = map;
			if (!map.empty() && !has_map(map))
			{
				show_notice("You don't have the map " + toast::sanitize_name(map), "You can only play if the leader picks another one");
			}
		}
	}

	void forget_old_member(game::PartyData* party, const game::netadr_s& from)
	{
		const auto index = native_party::find_member(party, from);
		if (index >= 0 && index != party->currentHost.hostNum && party->partyMembers[index].status == MEMBER_PRESENT)
		{
			game::Party_RemoveMember(party, static_cast<uint8_t>(index), 0, "rejoinRequest");
		}
	}

	bool handle_message(game::PartyData* party, const char* command, const game::netadr_s& from)
	{
		if (*command - '0' != party->partyId)
		{
			return false;
		}

		const auto is_command = [command](const char* name)
		{
			return _stricmp(command + 1, name) == 0;
		};

		if (party == game::g_partyData)
		{
			// The engine would pull us out of the lobby or match for a member who is in the menu.
			if (is_command("pa_clientpres") && native_party::is_leading_party())
			{
				return true;
			}

			// The engine has no use for a member's keepalive, all that members in a lobby or a match send.
			if (native_party::is_leading_party() && (is_command("clientinfo") || is_command("keepalive")))
			{
				heard_from_member(party, from);
			}

			// Nobody is pulled out of a match, the leader asks again later.
			return is_command("pa_presence") && !native_party::is_menu_ready();
		}

		// The engine would wait for a missing map forever.
		if (is_command("go") && party->party_systemActive && !party->areWeHost && game::PartyClient_IsFromHost(party, &from))
		{
			const std::string map = game::Cmd_Argv(4);
			if (!has_map(map))
			{
				show_notice("The match started without you", "You don't have the map " + toast::sanitize_name(map));
				command::execute("xstopparty");
				return true;
			}
		}

		return false;
	}

	bool is_in_leaders_match()
	{
		const auto* party = game::g_partyData.get();
		return party->inParty && !party->areWeHost && game::CL_IsCgameInitialized() && !game::VirtualLobby_Loaded() && !game::SV_Loaded()
			&& game::PartyClient_IsFromHost(party, &party::get_target());
	}

	bool is_hosting_others()
	{
		return game::SV_Loaded() && !game::VirtualLobby_Loaded() && party::get_client_count() - party::get_bot_count() > 1;
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (!native_party::is_enabled())
			{
				return;
			}

			bring_members_to_lobby_hook.create(0x14022B3F0, bring_members_to_lobby_stub);
			lost_lobby_member_hook.create(0x1402262E0, lost_lobby_member_stub);
			join_ended_hook.create(0x1402345C0, join_ended_stub);
			takes_members_asleep_hook.create(0x14022DC20, takes_members_asleep_stub);
			parse_playlists_hook.create(0x1403B4DC0, parse_playlists_stub);
			apply_playlist_rules_hook.create(0x1403B4AF0, apply_playlist_rules_stub);
			get_lobby_team_hook.create(0x1404427A0, get_lobby_team_stub);
			finish_public_session_hook.create(0x14002EB40, finish_public_session_stub);
			is_series_over_hook.create(0x140442B70, is_series_over_stub);

			// A public lobby would play on a rented server, but here its host always runs the match.
			utils::hook::set<uint16_t>(0x1402236B7, 0xE990);

			// It would also look for a better host among the members before the start.
			utils::hook::set(0x140230780, 0xC3C031);

			// Its host would sit in a random slot, and sv_find_reconnect_slot_stub takes whoever has the first one for the host.
			utils::hook::set<uint8_t>(0x140230EFB, 0xEB);

			// A member would search for the host's server too, and leave the lobby when that fails.
			utils::hook::nop(0x14021FD7F, 5);

			network::on("partyLobby", handle_offer);

			// The member can follow, so only now a slot is held for them: Start waits until held slots are filled.
			network::on("partyFollow", [](const game::netadr_s& from, const std::string&)
			{
				if (!native_party::is_leading_party() || !is_own_lobby_open())
				{
					return;
				}

				const auto member = native_party::find_member(game::g_partyData, from);
				if (member >= 0)
				{
					bring_member(member);
				}
			});

			scheduler::loop(offer_lobby, scheduler::pipeline::main, 1s);
			scheduler::loop(keep_party_on_one_team, scheduler::pipeline::main, 1s);
			scheduler::loop(check_lobby_map, scheduler::pipeline::main, 500ms);
			scheduler::loop(drop_silent_members, scheduler::pipeline::main, 5s);
		}
	};
}

REGISTER_COMPONENT(party_lobby::component)
