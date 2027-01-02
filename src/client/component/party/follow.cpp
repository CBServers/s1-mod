#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "component/command.hpp"
#include "component/console.hpp"
#include "component/network.hpp"
#include "component/party.hpp"
#include "component/scheduler.hpp"
#include "component/toast.hpp"
#include "follow.hpp"
#include "lobby.hpp"
#include "native.hpp"

#include "game/ui_scripting/execution.hpp"

#include <utils/cryptography.hpp>
#include <utils/hook.hpp>
#include <utils/string.hpp>

namespace party_follow
{
	namespace
	{
		using steady_clock = std::chrono::steady_clock;

		constexpr auto TICK = 250ms;
		constexpr auto SEND_INTERVAL = 5s;
		constexpr auto RETURN_INTERVAL = 500ms;
		constexpr auto RETURN_DURATION = 10s;
		constexpr auto MENU_GRACE = 3s;
		constexpr auto AWAY_LIMIT = 120s; // a player who is loading a map says nothing for a while
		constexpr auto ROOM_ANSWER_LIMIT = 2min; // loading may come in between
		constexpr auto STANDSTILL = 1s;

		constexpr size_t MAX_MESSAGE_LENGTH = 512;
		constexpr size_t ID_LENGTH = 8;
		constexpr size_t MAX_PASSWORD_LENGTH = 64;

		// The server we joined ourselves, announced to the party once we are in.
		struct lead
		{
			game::netadr_s server{};
			std::string id{};
			std::string hostname{};
			bool needs_password{};
			bool active{};
			steady_clock::time_point last_sent{};
			std::optional<steady_clock::time_point> in_menus_since{};
			std::unordered_set<uint64_t> members_here{}; // who followed and has not been back in the menus since
		};

		// Members still on the server we left are asked to leave too.
		struct homecoming
		{
			lead from{};
			steady_clock::time_point until{};
			steady_clock::time_point last_sent{};
		};

		struct room_answer
		{
			game::netadr_s server{};
			bool with_party{};
			steady_clock::time_point until{};
		};

		// All state below is touched only on the main thread, so no locking is needed.
		std::optional<lead> leading;
		std::optional<homecoming> returning;
		std::optional<game::netadr_s> room_question;
		std::optional<room_answer> answered_room;
		std::optional<game::netadr_s> dedicated_server; // the last one we connected to

		// Every server gets one try, so whoever leaves it or can't get in is not pulled back.
		std::string handled_id;
		std::string announced_id;
		std::string returned_id;

		std::unordered_map<uint64_t, steady_clock::time_point> away_members;
		std::optional<steady_clock::time_point> away_leader;
		std::optional<game::netadr_s> leader_server; // where the leader is, until they are back in the menus

		bool is_member()
		{
			const auto* party = game::g_partyData.get();
			return party->inParty && !party->areWeHost && party->session;
		}

		bool is_leading_others()
		{
			return native_party::is_leading_party() && native_party::count_members(game::g_partyData) > 1;
		}

		bool is_from_leader(const game::netadr_s& from)
		{
			return is_member() && game::PartyClient_IsFromHost(game::g_partyData, &from);
		}

		bool is_in_match()
		{
			return game::CL_IsCgameInitialized() && !game::VirtualLobby_Loaded();
		}

		bool is_on_server(const game::netadr_s& server)
		{
			return is_in_match() && !game::SV_Loaded() && party::get_target() == server;
		}

		std::string get_password()
		{
			const auto* password = game::Dvar_FindVar("password");
			return password && password->current.string ? password->current.string : "";
		}

		std::optional<std::string> read_password(const std::string& text)
		{
			const auto is_hex = std::ranges::all_of(text, [](const char c)
			{
				return std::isxdigit(static_cast<unsigned char>(c)) != 0;
			});
			if (!is_hex || text.size() % 2 || text.size() > MAX_PASSWORD_LENGTH * 2)
			{
				return {};
			}

			std::string password;
			for (size_t i = 0; i < text.size(); i += 2)
			{
				password.push_back(static_cast<char>(std::stoi(text.substr(i, 2), nullptr, 16)));
			}

			const auto is_text = std::ranges::all_of(password, [](const char c) { return c >= 0x20 && c < 0x7F; });
			return is_text ? std::make_optional(password) : std::nullopt;
		}

		// Only numbers, or the address would be looked up as a host name. A server on the leader's own PC is where the leader is.
		std::optional<game::netadr_s> read_server(const std::string& text, const game::netadr_s& leader)
		{
			if (text.empty() || text.find_first_not_of("0123456789.:") != std::string::npos)
			{
				return {};
			}

			auto server = network::address_from_string(text);
			if (server.type == game::NA_IP && server.ip[0] == 127)
			{
				server.addr = leader.addr;
			}

			return network::is_connectable_address(server) ? std::make_optional(server) : std::nullopt;
		}

		utils::info_string describe(const lead& target)
		{
			utils::info_string info{};
			info.set("id", target.id);
			info.set("server", network::address_to_string(target.server));
			return info;
		}

		void send_server(lead& target)
		{
			target.last_sent = steady_clock::now();
			const auto password = target.needs_password ? get_password() : "";
			if (password.size() > MAX_PASSWORD_LENGTH || (target.needs_password && password.empty()))
			{
				return;
			}

			auto info = describe(target);
			info.set("hostname", target.hostname);
			info.set("mode", std::to_string(game::Com_GetCurrentCoDPlayMode()));

			if (!password.empty())
			{
				info.set("password", utils::string::dump_hex(password, ""));
			}

			native_party::send_to_party("partyServer", info.build());
		}

		void update_lead()
		{
			if (answered_room && is_on_server(answered_room->server))
			{
				answered_room.reset();
			}

			if (!leading)
			{
				return;
			}

			const auto now = steady_clock::now();
			if (is_on_server(leading->server))
			{
				leading->in_menus_since.reset();
				if (!leading->active)
				{
					leading->active = true;
					console::info("[party] on %s, the party follows\n", network::address_for_log(leading->server).data());
				}

				if (now - leading->last_sent >= SEND_INTERVAL)
				{
					send_server(*leading);
				}
				return;
			}

			// A map change is no reason to stop, being back in the menus is.
			if (!leading->active || !native_party::is_menu_ready())
			{
				leading->in_menus_since.reset();
				return;
			}

			if (!leading->in_menus_since)
			{
				leading->in_menus_since = now;
			}
			else if (now - *leading->in_menus_since >= MENU_GRACE)
			{
				console::info("[party] left the server, the party no longer follows there\n");
				leading.reset();
			}
		}

		void update_return()
		{
			if (!returning)
			{
				return;
			}

			const auto now = steady_clock::now();
			if (now >= returning->until)
			{
				returning.reset();
			}
			else if (now - returning->last_sent >= RETURN_INTERVAL)
			{
				returning->last_sent = now;
				native_party::send_to_party("partyReturn", describe(returning->from).build());
			}
		}

		void send_away(const bool is_away)
		{
			native_party::send_to_party("partyAway", is_away ? "1" : "0");
		}

		void update_away()
		{
			static bool was_away = false;
			static steady_clock::time_point last_sent{};

			const auto now = steady_clock::now();
			const auto is_away = !native_party::is_menu_ready();
			if (is_away != was_away || (is_away && now - last_sent >= SEND_INTERVAL))
			{
				was_away = is_away;
				last_sent = now;
				send_away(is_away);
			}
		}

		void forget_gone_members()
		{
			if (!leading)
			{
				return;
			}

			const auto* party = game::g_partyData.get();
			std::erase_if(leading->members_here, [party](const uint64_t xuid)
			{
				return !away_members.contains(xuid) || std::ranges::none_of(party->partyMembers, [xuid](const auto& member)
				{
					return member.status && member.xuid == xuid;
				});
			});
		}

		// The engine counts silence as gone after 25 seconds while the party is awake.
		void keep_away_players()
		{
			const auto now = steady_clock::now();
			const auto is_over = [now](const steady_clock::time_point since)
			{
				return now - since > AWAY_LIMIT;
			};

			std::erase_if(away_members, [&](const auto& entry) { return is_over(entry.second); });
			if (away_leader && is_over(*away_leader))
			{
				away_leader.reset();
			}

			forget_gone_members();
			if (native_party::is_leading_party())
			{
				// Out of the old party: whoever joins it again follows again.
				leader_server.reset();
				handled_id.clear();
			}

			auto* party = game::g_partyData.get();
			if (!party->party_systemActive)
			{
				return;
			}

			if (native_party::is_leading_party())
			{
				for (auto& member : party->partyMembers)
				{
					if (member.status && away_members.contains(member.xuid))
					{
						member.lastHeardTime = game::Sys_Milliseconds();
					}
				}
			}
			else if (away_leader && is_member())
			{
				game::PartyClient_HeardFromHost(party, &party->currentHost);
			}
		}

		utils::hook::detour party_frame_hook;

		// Loading a map stands our own game still, and the engine would then count everyone else as silent.
		void* party_frame_stub(game::PartyData* party, const int client, const int time)
		{
			static auto last_frame = steady_clock::now();
			if (party == game::g_partyData)
			{
				const auto now = steady_clock::now();
				if (now - std::exchange(last_frame, now) >= STANDSTILL)
				{
					if (native_party::is_leading_party())
					{
						for (auto& member : party->partyMembers)
						{
							member.lastHeardTime = game::Sys_Milliseconds();
						}
					}
					else if (is_member())
					{
						game::PartyClient_HeardFromHost(party, &party->currentHost);
					}
				}
			}

			return party_frame_hook.invoke<void*>(party, client, time);
		}

		void handle_away(const game::netadr_s& from, const std::string& data)
		{
			if (data != "1" && data != "0")
			{
				return;
			}

			const auto now = steady_clock::now();
			if (native_party::is_leading_party())
			{
				auto* party = game::g_partyData.get();
				const auto index = native_party::find_member(party, from);
				if (index < 0 || index == party->currentHost.hostNum)
				{
					return;
				}

				auto& member = party->partyMembers[index];
				member.lastHeardTime = game::Sys_Milliseconds();
				if (data == "1")
				{
					away_members[member.xuid] = now;
				}
				else
				{
					away_members.erase(member.xuid);
				}
			}
			else if (is_from_leader(from))
			{
				away_leader = data == "1" ? std::make_optional(now) : std::nullopt;
				if (!away_leader)
				{
					leader_server.reset();
				}
			}
		}

		// A member is on the server we lead the party to.
		void handle_here(const game::netadr_s& from, const std::string& data)
		{
			if (!leading || data != leading->id || !native_party::is_leading_party())
			{
				return;
			}

			const auto* party = game::g_partyData.get();
			const auto index = native_party::find_member(party, from);
			if (index >= 0 && index != party->currentHost.hostNum)
			{
				leading->members_here.insert(party->partyMembers[index].xuid);
			}
		}

		void handle_server(const game::netadr_s& from, const std::string& data)
		{
			if (data.size() > MAX_MESSAGE_LENGTH || !is_from_leader(from))
			{
				return;
			}

			const utils::info_string info{data};
			const auto id = info.get("id");
			const auto server = read_server(info.get("server"), from);
			const auto password = read_password(info.get("password"));
			if (id.size() != ID_LENGTH || !server || !password
				|| std::atoi(info.get("mode").data()) != game::Com_GetCurrentCoDPlayMode())
			{
				return;
			}

			leader_server = server;
			if (is_on_server(*server))
			{
				handled_id = id;
				native_party::send_to_party("partyHere", id);
				return;
			}

			if (id == handled_id)
			{
				return;
			}

			auto hostname = toast::sanitize_name(info.get("hostname"));
			if (hostname.empty())
			{
				hostname = network::net_adr_to_string(*server);
			}

			if (is_in_match())
			{
				if (std::exchange(announced_id, id) != id)
				{
					console::info("[party] the leader joined %s, following once back in the menus\n", network::address_for_log(*server).data());
					toast::show("PARTY", "The leader joined " + hostname, "You follow when you leave this match");
				}
				return;
			}

			// The leader repeats it, so a better moment comes.
			if (!native_party::is_menu_ready() || native_party::is_joining() || party::is_connecting())
			{
				return;
			}

			handled_id = id;
			if (!password->empty())
			{
				game::Dvar_SetFromStringByNameFromSource("password", password->data(), game::DVAR_SOURCE_INTERNAL);
			}

			console::info("[party] following the leader to %s\n", network::address_for_log(*server).data());
			toast::show("PARTY", "Following the leader", hostname);
			party::connect(*server);
		}

		// Leaving a match restarts the menu, and a toast shown before is lost with it.
		void show_in_menus(const std::string& title, const std::string& body)
		{
			scheduler::schedule([=, until = steady_clock::now() + AWAY_LIMIT]
			{
				if (native_party::is_menu_ready())
				{
					toast::show("PARTY", title, body);
					return scheduler::cond_end;
				}

				return steady_clock::now() > until ? scheduler::cond_end : scheduler::cond_continue;
			}, scheduler::pipeline::main, 2s);
		}

		void handle_return(const game::netadr_s& from, const std::string& data)
		{
			if (data.size() > MAX_MESSAGE_LENGTH || !is_from_leader(from))
			{
				return;
			}

			const utils::info_string info{data};
			const auto id = info.get("id");
			const auto server = read_server(info.get("server"), from);
			if (id.size() != ID_LENGTH || id == returned_id || !server || !is_on_server(*server))
			{
				return;
			}

			returned_id = id;
			handled_id = id;
			console::info("[party] the leader left with the party\n");
			leave_match();
			show_in_menus("You left with the party", "The leader took everyone back to the menu");
		}

		// "party_leave_together", from the pause menu's question
		void bring_party_back()
		{
			if (!leading || !leading->active || !is_leading_others())
			{
				return;
			}

			console::info("[party] leaving the server with the party\n");
			returning = homecoming{*leading, steady_clock::now() + RETURN_DURATION, {}};
			leading.reset();
			update_return();
		}

		// "party_room <0 don't join, 1 with the party, 2 alone>", from the question about room
		void answer_room_question(const command::params& params)
		{
			if (!room_question || params.size() != 2)
			{
				return;
			}

			const auto server = *room_question;
			room_question.reset();

			const auto choice = std::atoi(params.get(1));
			if (choice == 1 || choice == 2)
			{
				answered_room = room_answer{server, choice == 1, steady_clock::now() + ROOM_ANSWER_LIMIT};
				party::connect(server);
			}
		}

		void ask_about_room(const lead& target, const int open_slots, const int party_size)
		{
			room_question = target.server;
			ui_scripting::leave_menu("popup_acceptinginvite");

			const auto name = target.hostname.empty() ? "The server"s : target.hostname;
			const std::string message = utils::string::va("%s has room for %i, and your party has %i players.", name.data(),
				open_slots, party_size);
			scheduler::once([message]
			{
				ui_scripting::notify("cb_party_room", {{"text", message}});
			}, scheduler::pipeline::main, 250ms);
		}

		// Being kicked from a server ends the party in the engine. In the leader's own match that is fine.
		bool keeps_party_after_kick()
		{
			return game::g_partyData->inParty && native_party::count_members(game::g_partyData) > 1
				&& dedicated_server && party::get_target() == *dedicated_server && !game::SV_Loaded();
		}

		bool kept_party = false;

		void stop_party_after_kick_stub(game::PartyData* party)
		{
			kept_party = keeps_party_after_kick();
			if (!kept_party)
			{
				game::Party_StopParty(party);
			}
		}

		void start_party_after_kick_stub(const int client, const char* command)
		{
			if (!std::exchange(kept_party, false))
			{
				game::Cbuf_AddText(client, command);
			}
		}
	}

	bool begin(const game::netadr_s& server, const utils::info_string& info)
	{
		room_question.reset();

		const auto is_dedicated = std::atoi(info.get("dedicated").data()) != 0;
		dedicated_server = is_dedicated ? std::make_optional(server) : std::nullopt;

		if (!native_party::is_enabled() || !native_party::is_leading_party() || !is_dedicated)
		{
			leading.reset();
			return true;
		}

		// A second try is still the same trip.
		if (leading && leading->server == server)
		{
			return true;
		}

		lead target{};
		target.server = server;
		target.id = utils::cryptography::random::get_challenge();
		target.hostname = toast::sanitize_name(info.get("hostname"));
		target.needs_password = info.get("isPrivate") == "1";
		leading.reset();

		const auto party_size = native_party::count_members(game::g_partyData);
		const auto players = std::max(0, std::atoi(info.get("clients").data()) - std::atoi(info.get("bots").data()));
		const auto open_slots = std::atoi(info.get("sv_maxclients").data()) - players;

		if (answered_room && answered_room->server == server && steady_clock::now() < answered_room->until)
		{
			if (!answered_room->with_party)
			{
				return true;
			}
		}
		else if (party_size > 1 && open_slots > 0 && open_slots < party_size)
		{
			ask_about_room(target, open_slots, party_size);
			return false;
		}

		leading = std::move(target);
		return true;
	}

	bool is_on_dedicated_server()
	{
		return dedicated_server && is_on_server(*dedicated_server);
	}

	bool leaves_party()
	{
		if (party_lobby::is_in_leaders_match())
		{
			return true;
		}

		if (!is_on_dedicated_server())
		{
			return false;
		}

		return native_party::is_leading_party() ? leading && !leading->members_here.empty()
			: is_member() && away_leader && leader_server && is_on_server(*leader_server);
	}

	void leave_match()
	{
		command::execute("xstopparty");
		if (auto* private_match = game::Dvar_FindVar("xblive_privatematch"))
		{
			game::Dvar_SetBool(private_match, false);
		}
		command::execute("disconnect");
		command::execute("onlinegame 1");
	}

	void announce_loading()
	{
		if (native_party::is_enabled())
		{
			send_away(true);
		}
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

			party_frame_hook.create(0x140222E10, party_frame_stub);
			utils::hook::call(0x140209C9F, stop_party_after_kick_stub);
			utils::hook::call(0x140209CB6, start_party_after_kick_stub);

			network::on("partyServer", handle_server);
			network::on("partyHere", handle_here);
			network::on("partyReturn", handle_return);
			network::on("partyAway", handle_away);

			command::add("party_leave_together", bring_party_back);
			command::add("party_room", answer_room_question);

			scheduler::loop([]
			{
				update_lead();
				update_return();
				update_away();
			}, scheduler::pipeline::main, TICK);
			scheduler::loop(keep_away_players, scheduler::pipeline::main, 1s);
		}
	};
}

REGISTER_COMPONENT(party_follow::component)
