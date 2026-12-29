#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"
#include "game/dvars.hpp"

#include "server_list.hpp"
#include "console.hpp"
#include "localized_strings.hpp"
#include "network.hpp"
#include "scheduler.hpp"
#include "party.hpp"

#include <utils/cryptography.hpp>
#include <utils/string.hpp>
#include <utils/hook.hpp>
#include <utils/concurrency.hpp>
#include <utils/thread.hpp>

#define DEFAULT_MASTER_SERVERS "server.alterware.dev:20810 master.cbservers.xyz:20810"
#define DEFAULT_MASTER_SERVER_PORT "20810"

namespace server_list
{
	namespace
	{
		const int server_limit = 14;

		struct server_info
		{
			// gotta add more to this
			int clients;
			int max_clients;
			int bots;
			int ping;
			std::string host_name;
			std::string map_name;
			std::string game_type;
			game::CodPlayMode play_mode;
			char in_game;
			game::netadr_s address;
		};

		struct
		{
			std::unordered_set<game::netadr_s> asked_masters{};
			std::unordered_set<game::netadr_s> listed_servers{};
			std::unordered_map<game::netadr_s, int> queued_servers{};
		} master_state;

		constexpr auto MASTER_ADDRESS_LIFETIME = 5min;

		struct master_address
		{
			std::optional<game::netadr_s> address{};
			bool resolving = false;
			std::chrono::steady_clock::time_point resolved_at{};
			std::vector<master_callback> waiting{};
		};

		// Keyed by "host:port"
		utils::concurrency::container<std::unordered_map<std::string, master_address>> master_addresses;

		std::mutex mutex;
		std::vector<server_info> servers;

		size_t server_list_page = 0;
		volatile bool update_server_list = false;
		std::chrono::high_resolution_clock::time_point last_scroll{};

		size_t get_page_count()
		{
			const auto count = servers.size() / server_limit;
			return count + (servers.size() % server_limit > 0);
		}

		size_t get_page_base_index()
		{
			return server_list_page * server_limit;
		}

		std::vector<std::string> get_master_servers()
		{
			std::string list = dvars::master_servers ? dvars::master_servers->current.string : DEFAULT_MASTER_SERVERS;

			// Configs from before the list existed pin a single master
			if (dvars::master_server_ip && dvars::master_server_port && *dvars::master_server_ip->current.string)
			{
				list = utils::string::va("%s:%s",
					dvars::master_server_ip->current.string, dvars::master_server_port->current.string);
			}

			std::ranges::replace(list, ',', ' ');

			std::vector<std::string> masters{};
			std::istringstream stream(list);
			for (std::string master{}; stream >> master;)
			{
				if (master.find(':') == std::string::npos)
				{
					master.append(":" DEFAULT_MASTER_SERVER_PORT);
				}

				if (std::ranges::find(masters, master) == masters.end())
				{
					masters.push_back(master);
				}
			}

			return masters;
		}

		void finish_master_lookup(const std::string& master, const std::string& numeric)
		{
			const auto address = numeric.empty() ? game::netadr_s{} : network::address_from_string(numeric);
			const auto resolved = network::is_ip_address(address);
			if (!resolved)
			{
				console::warn("Could not resolve master server \"%s\"\n", master.data());
			}

			std::vector<master_callback> waiting{};
			master_addresses.access([&](std::unordered_map<std::string, master_address>& addresses)
			{
				auto& entry = addresses[master];
				entry.resolving = false;
				waiting.swap(entry.waiting);

				// A failed refresh keeps the address that last worked
				if (resolved)
				{
					entry.address = address;
					entry.resolved_at = std::chrono::steady_clock::now();
				}
			});

			if (resolved)
			{
				for (const auto& callback : waiting)
				{
					callback(address);
				}
			}
		}

		// Blocks on DNS, so it gets a thread of its own per master
		void resolve_master(const std::string& master)
		{
			const auto separator = master.rfind(':');
			const auto ip = network::resolve_ipv4(master.substr(0, separator));
			const auto numeric = ip.empty() ? ip : ip + master.substr(separator);

			scheduler::once([master, numeric]
			{
				finish_master_lookup(master, numeric);
			}, scheduler::pipeline::main);
		}

		void query_master(const game::netadr_s& master)
		{
			{
				std::lock_guard<std::mutex> _(mutex);
				if (!master_state.asked_masters.insert(master).second)
				{
					return;
				}
			}

			network::send(master, "getservers", utils::string::va("S1 %i full empty", PROTOCOL));
		}

		void refresh_server_list()
		{
			{
				std::lock_guard<std::mutex> _(mutex);
				servers.clear();
				master_state.asked_masters.clear();
				master_state.listed_servers.clear();
				master_state.queued_servers.clear();
				server_list_page = 0;
			}

			party::reset_connect_state();

			for_each_master_server(query_master);
		}

		void join_server(int, int, const int index)
		{
			std::lock_guard<std::mutex> _(mutex);

			const auto i = static_cast<size_t>(index) + get_page_base_index();
			if (i < servers.size())
			{
				static auto last_index = ~0ull;
				if (last_index != i)
				{
					last_index = i;
				}
				else
				{
					printf("Connecting to (%d - %zu): %s\n", index, i, servers[i].host_name.data());
					party::connect(servers[i].address);
				}
			}
		}

		void trigger_refresh()
		{
			update_server_list = true;
		}

		int ui_feeder_count()
		{
			std::lock_guard<std::mutex> _(mutex);
			if (update_server_list)
			{
				update_server_list = false;
				return 0;
			}
			const auto count = static_cast<int>(servers.size());
			const auto index = get_page_base_index();
			const auto diff = count - index;
			return diff > server_limit ? server_limit : static_cast<int>(diff);
		}

		const char* ui_feeder_item_text(int /*localClientNum*/, void* /*a2*/, void* /*a3*/, const int index,
		                                const int column)
		{
			std::lock_guard<std::mutex> _(mutex);

			const auto i = get_page_base_index() + index;

			if (i >= servers.size())
			{
				return "";
			}

			if (column == 0)
			{
				return servers[i].host_name.empty() ? "" : utils::string::va("%s", servers[i].host_name.data());
			}

			if (column == 1)
			{
				return servers[i].map_name.empty() ? "" : utils::string::va("%s", servers[i].map_name.data());
			}

			if (column == 2)
			{
				return servers[i].game_type.empty() ? "" : utils::string::va("%s", servers[i].game_type.data());
			}

			if (column == 3)
			{
				return utils::string::va("%d/%d [%d]", servers[i].clients, servers[i].max_clients,
					servers[i].bots);
			}

			if (column == 4)
			{
				return servers[i].ping ? utils::string::va("%d", servers[i].ping) : "";
			}

			return "";
		}

		void sort_serverlist()
		{
			std::ranges::stable_sort(servers, [](const server_info& a, const server_info& b)
			{
				if (a.clients == b.clients)
				{
					return a.ping < b.ping;
				}

				return a.clients > b.clients;
			});
		}

		void insert_server(server_info&& server)
		{
			std::lock_guard<std::mutex> _(mutex);
			servers.emplace_back(std::move(server));
			sort_serverlist();
			trigger_refresh();
		}

		void do_frame_work()
		{
			auto& queue = master_state.queued_servers;
			if (queue.empty())
			{
				return;
			}

			std::lock_guard<std::mutex> _(mutex);

			size_t queried_servers = 0;
			const size_t query_limit = 3;

			for (auto i = queue.begin(); i != queue.end();)
			{
				if (i->second)
				{
					const auto now = game::Sys_Milliseconds();
					if (now - i->second > 10'000)
					{
						i = queue.erase(i);
						continue;
					}
				}
				else if (queried_servers++ < query_limit)
				{
					i->second = game::Sys_Milliseconds();
					network::send(i->first, "getInfo", utils::cryptography::random::get_challenge());
				}

				++i;
			}
		}

		bool is_server_list_open()
		{
			return game::Menu_IsMenuOpenAndVisible(0, "menu_systemlink_join");
		}

		bool is_scrolling_disabled()
		{
			return update_server_list || (std::chrono::high_resolution_clock::now() - last_scroll) < 500ms;
		}

		bool scroll_down()
		{
			if (!is_server_list_open())
			{
				return false;
			}

			if (!is_scrolling_disabled() && server_list_page + 1 < get_page_count())
			{
				last_scroll = std::chrono::high_resolution_clock::now();
				++server_list_page;
				trigger_refresh();
			}

			return true;
		}

		bool scroll_up()
		{
			if (!is_server_list_open())
			{
				return false;
			}

			if (!is_scrolling_disabled() && server_list_page > 0)
			{
				last_scroll = std::chrono::high_resolution_clock::now();
				--server_list_page;
				trigger_refresh();
			}

			return true;
		}

		void resize_host_name(std::string& name)
		{
			name = utils::string::split(name, '\n').front();

			game::Font_s* font;
			if (game::Com_GetCurrentCoDPlayMode() == game::CODPLAYMODE_ZOMBIES)
			{
				font = game::R_RegisterFont("fonts/zmBodyFont");
			}
			else
			{
				font = game::R_RegisterFont("fonts/bodyFont");
			}
			auto text_size = game::UI_TextWidth(name.data(), 32, font, 1.0f);

			while (text_size > 450)
			{
				text_size = game::UI_TextWidth(name.data(), 32, font, 1.0f);
				name.pop_back();
			}
		}

		void lui_open_menu_stub(int /*controllerIndex*/, const char* /*menu*/, int /*a3*/, int /*a4*/,
		                        unsigned int /*a5*/)
		{
			refresh_server_list();
			game::Cmd_ExecuteSingleCommand(0, 0, "lui_open menu_systemlink_join\n");
		}
	}

	bool sl_key_event(const int key, const int down)
	{
		if (down)
		{
			if (key == game::keyNum_t::K_MWHEELUP)
			{
				return !scroll_up();
			}

			if (key == game::keyNum_t::K_MWHEELDOWN)
			{
				return !scroll_down();
			}
		}

		return true;
	}

	void for_each_master_server(const master_callback& callback)
	{
		for (const auto& master : get_master_servers())
		{
			std::optional<game::netadr_s> address{};
			auto resolve = false;

			master_addresses.access([&](std::unordered_map<std::string, master_address>& addresses)
			{
				auto& entry = addresses[master];
				address = entry.address;
				if (!address)
				{
					entry.waiting.push_back(callback);
				}

				const auto age = std::chrono::steady_clock::now() - entry.resolved_at;
				if (!entry.resolving && (!address || age >= MASTER_ADDRESS_LIFETIME))
				{
					entry.resolving = true;
					resolve = true;
				}
			});

			if (resolve)
			{
				utils::thread::create_named_thread("Master DNS", resolve_master, master).detach();
			}

			if (address)
			{
				callback(*address);
			}
		}
	}

	bool is_master_server(const game::netadr_s& address)
	{
		const auto masters = get_master_servers();
		return master_addresses.access<bool>([&](const std::unordered_map<std::string, master_address>& addresses)
		{
			return std::ranges::any_of(masters, [&](const std::string& master)
			{
				const auto entry = addresses.find(master);
				return entry != addresses.end() && entry->second.address && *entry->second.address == address;
			});
		});
	}

	void handle_info_response(const game::netadr_s& address, const utils::info_string& info)
	{
		// Don't show servers that aren't dedicated!
		const auto dedicated = info.get("dedicated");
		if (dedicated != "1"s)
		{
			return;
		}

		// Don't show servers that aren't running!
		const auto sv_running = info.get("sv_running");
		if (sv_running != "1"s)
		{
			return;
		}

		// Only handle servers of the same playmode!
		const auto playmode = static_cast<game::CodPlayMode>(std::atoi(info.get("playmode").data()));
		if (game::Com_GetCurrentCoDPlayMode() != playmode)
		{
			return;
		}

		int start_time{};
		const auto now = game::Sys_Milliseconds();

		{
			std::lock_guard<std::mutex> _(mutex);
			const auto entry = master_state.queued_servers.find(address);

			if (entry == master_state.queued_servers.end() || !entry->second)
			{
				return;
			}

			start_time = entry->second;
			master_state.queued_servers.erase(entry);
		}

		server_info server{};
		server.address = address;
		server.host_name = info.get("hostname");
		server.map_name = game::UI_GetMapDisplayName(info.get("mapname").data());
		server.game_type = game::UI_GetGameTypeDisplayName(info.get("gametype").data());
		server.play_mode = playmode;
		server.clients = std::atoi(info.get("clients").data());
		server.max_clients = std::atoi(info.get("sv_maxclients").data());
		server.bots = std::atoi(info.get("bots").data());
		server.ping = std::min(now - start_time, 999);

		server.in_game = 1;

		resize_host_name(server.host_name);

		insert_server(std::move(server));
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (!game::environment::is_sp())
			{
				scheduler::once([]()
				{
					// masterServers is a list of host:port, setting masterServerIP uses only that one instead
					dvars::master_servers = game::Dvar_RegisterString("masterServers", DEFAULT_MASTER_SERVERS, game::DVAR_FLAG_NONE);
					dvars::master_server_ip = game::Dvar_RegisterString("masterServerIP", "", game::DVAR_FLAG_NONE);
					dvars::master_server_port = game::Dvar_RegisterString("masterServerPort", DEFAULT_MASTER_SERVER_PORT, game::DVAR_FLAG_NONE);
				}, scheduler::pipeline::main);
			}

			if (!game::environment::is_mp()) return;

			// replace UI_RunMenuScript call in LUI_CoD_LuaCall_RefreshServerList to our refresh_servers
			utils::hook::call(0x1400F5AA1, &refresh_server_list);
			utils::hook::call(0x1400F5F26, &join_server);
			utils::hook::nop(0x1400F5F45, 5);

			// do feeder stuff
			utils::hook::call(0x1400F5B55, &ui_feeder_count);
			utils::hook::call(0x1400F5D35, &ui_feeder_item_text);

			scheduler::loop(do_frame_work, scheduler::pipeline::main);

			network::on("getServersResponse", [](const game::netadr_s& target, const std::string_view& data)
			{
				std::lock_guard<std::mutex> _(mutex);
				if (!master_state.asked_masters.contains(target))
				{
					return;
				}

				// entries are '\' + 4 byte ip + 2 byte port; the final packet ends with "\EOT\0\0\0"
				for (size_t i = 0; i + 7 <= data.size() && data[i] == '\\'; i += 7)
				{
					if (std::memcmp(data.data() + i + 1, "EOT\0\0\0", 6) == 0)
					{
						break;
					}

					game::netadr_s address{};
					address.type = game::NA_IP;
					std::memcpy(&address.ip[0], data.data() + i + 1, 4);
					std::memcpy(&address.port, data.data() + i + 5, 2);

					// another master may have listed it already
					if (master_state.listed_servers.insert(address).second)
					{
						master_state.queued_servers[address] = 0;
					}
				}
			});
		}
	};
}

REGISTER_COMPONENT(server_list::component)
