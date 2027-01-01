#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"
#include "game/engine/sv_game.hpp"

#include "command.hpp"
#include "console.hpp"
#include "scheduler.hpp"

#include <utils/hook.hpp>

// Every text a script shows takes one of 649 slots, and the map files fill most of them before a script runs.
// Here the server gives slots nothing shows any more to new texts, also those of the map files.
namespace hud_strings
{
	namespace
	{
		constexpr auto first_string = 541;
		constexpr auto max_strings = 650;
		constexpr auto max_hud_elems = 1024;
		constexpr auto max_agents = 24;

		struct slot
		{
			std::uint64_t last_used;
			bool replaced; // holds another text than the map files say
			bool kept; // the menus look it up when they get a message, maybe after the slot would have a new text
		};

		std::array<slot, max_strings> slots{};
		std::uint64_t use_count = 0;

		// What the server this client plays on has replaced
		std::array<bool, max_strings> replaced_by_server{};

		const game::mp::client_t* gamestate_client = nullptr;
		std::array<int, 18> told_at{};

		utils::hook::detour update_hud_elems_hook;

		bool is_from_map_files(const int config_string)
		{
			return utils::hook::invoke<BOOL>(0x140128B00, config_string);
		}

		// Older clients leave the game when a string of the map files changes
		bool knows_replaced_strings(const game::mp::client_t* client)
		{
			return client && std::strstr(client->userinfo, "\\cl_replacedStrings\\1");
		}

		std::array<bool, max_strings> get_shown_strings()
		{
			std::array<bool, max_strings> shown{};
			const auto add = [&shown](const int index)
			{
				if (index > 0 && index < max_strings)
				{
					shown[index] = true;
				}
			};

			for (auto i = 0; i < max_hud_elems; ++i)
			{
				const auto& elem = game::mp::g_hudelems[i].elem;
				if (elem.type)
				{
					add(elem.text);
					add(elem.label);
				}
			}

			const auto* agents = *game::mp::g_agents;
			for (auto i = 0; agents && i < max_agents; ++i)
			{
				add(agents[i].name);
			}

			return shown;
		}

		int find_unused_slot()
		{
			const auto shown = get_shown_strings();
			const auto get_rank = [](const int index)
			{
				const auto from_map_files = is_from_map_files(first_string + index) && !slots[index].replaced;
				const std::string_view text = game::SL_ConvertToString(game::mp::sv_configstrings[first_string + index]);

				// The last one that got free comes first: a slow client then gets one waiting update for it, not one per text
				return std::make_tuple(from_map_files, from_map_files && text.starts_with("ZOMBIE"),
				                       from_map_files ? slots[index].last_used : ~slots[index].last_used);
			};

			auto result = 0;
			for (auto i = 1; i < max_strings; ++i)
			{
				if (!shown[i] && !slots[i].kept && (!result || get_rank(i) < get_rank(result)))
				{
					result = i;
				}
			}

			return result;
		}

		void replace_string(const int index, const char* string)
		{
			slots[index].replaced = true;
			utils::hook::invoke<void>(0x140440C90, first_string + index, string);

			for (auto i = 0; i < *game::mp::svs_numclients; ++i)
			{
				auto& client = game::mp::svs_clients[i];
				if (client.header.state >= game::mp::CS_CLIENTLOADING && knows_replaced_strings(&client))
				{
					game::engine::SV_SendServerCommand(&client, game::SV_CMD_RELIABLE, "d %i %s", first_string + index, string);
				}
			}
		}

		int get_string_index(const char* string)
		{
			if (!string || !*string)
			{
				return 0;
			}

			const auto* strings = game::mp::sv_configstrings.get() + first_string;
			const auto empty = *game::mp::sv_emptyConfigString;
			const auto value = game::SL_FindString(string);

			auto index = 1;
			while (index < max_strings && strings[index] != empty && strings[index] != value)
			{
				++index;
			}

			if (index == max_strings)
			{
				index = find_unused_slot();
				if (!index)
				{
					console::error("No room for the text '%s', all %i are in use\n", string, max_strings - 1);
					return 0;
				}
			}

			slots[index].last_used = ++use_count;

			if (strings[index] != value)
			{
				if (is_from_map_files(first_string + index))
				{
					replace_string(index, string);
				}
				else
				{
					game::SV_SetConfigstring(first_string + index, string);
				}
			}

			return index;
		}

		int get_lui_string_index(const char* string, int /*start*/, unsigned int /*max*/, int /*create*/, const char* /*error*/)
		{
			const auto index = get_string_index(string);
			slots[index].kept = index != 0;
			return index;
		}

		void set_strings_of_map_files_stub(void* callback)
		{
			slots = {};
			utils::hook::invoke<void>(0x140128530, callback);
		}

		void write_gamestate_stub(const game::mp::client_t* client, game::msg_t* msg)
		{
			gamestate_client = client;
			utils::hook::invoke<void>(0x14043BF00, client, msg);
			gamestate_client = nullptr;
		}

		BOOL is_left_out_of_gamestate_stub(const int config_string)
		{
			const auto index = config_string - first_string;
			if (index > 0 && index < max_strings && slots[index].replaced && knows_replaced_strings(gamestate_client))
			{
				return FALSE;
			}

			return is_from_map_files(config_string);
		}

		void hide_replaced_string(int& index, bool& hidden)
		{
			if (index > 0 && index < max_strings && slots[index].replaced)
			{
				index = 0;
				hidden = true;
			}
		}

		void update_hud_elems_stub(char* player_state, const unsigned int client_num, const char which)
		{
			update_hud_elems_hook.invoke<void>(player_state, client_num, which);

			if (client_num >= static_cast<unsigned int>(*game::mp::svs_numclients) || client_num >= told_at.size())
			{
				return;
			}

			const auto& client = game::mp::svs_clients[client_num];
			if (client.testClient != game::TC_NONE || knows_replaced_strings(&client))
			{
				return;
			}

			auto hidden = false;
			for (const auto offset : {9204, 14364})
			{
				auto* elems = reinterpret_cast<game::mp::hudelem_s*>(player_state + offset);
				for (auto i = 0; i < 30 && elems[i].type; ++i)
				{
					hide_replaced_string(elems[i].text, hidden);
					hide_replaced_string(elems[i].label, hidden);
				}
			}

			if (hidden && client.header.state == game::mp::CS_ACTIVE && told_at[client_num] != client.lastConnectTime)
			{
				told_at[client_num] = client.lastConnectTime;
				game::engine::SV_GameSendServerCommand(static_cast<char>(client_num), game::SV_CMD_RELIABLE,
				                                       "f \"Update your S1x to see all texts here\"");
			}
		}

		// Client

		void parse_config_strings_stub(const int local_client_num, game::msg_t* msg)
		{
			replaced_by_server = {};
			utils::hook::invoke<void>(0x1402113A0, local_client_num, msg);
		}

		BOOL is_fixed_string_stub(const int config_string)
		{
			const auto index = config_string - first_string;
			if (index > 0 && index < max_strings)
			{
				replaced_by_server[index] = true;
				return FALSE;
			}

			return is_from_map_files(config_string);
		}

		BOOL is_read_from_map_files_stub(const int config_string)
		{
			const auto index = config_string - first_string;
			if (index > 0 && index < max_strings && replaced_by_server[index])
			{
				return FALSE;
			}

			return is_from_map_files(config_string);
		}

		void print_usage()
		{
			if (!game::SV_Loaded())
			{
				console::info("No server is running\n");
				return;
			}

			const auto shown = get_shown_strings();
			const auto* strings = game::mp::sv_configstrings.get() + first_string;
			auto map_files = 0, replaced = 0, scripts = 0;

			for (auto i = 1; i < max_strings; ++i)
			{
				if (is_from_map_files(first_string + i))
				{
					++(slots[i].replaced ? replaced : map_files);
				}
				else if (strings[i] != *game::mp::sv_emptyConfigString)
				{
					++scripts;
				}
			}

			console::info("Texts: %i of the map files, %i replaced by scripts, %i added by scripts, %i never used, %i on the screen now\n",
			              map_files, replaced, scripts, max_strings - 1 - map_files - replaced - scripts, static_cast<int>(std::ranges::count(shown, true)));
		}
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (game::environment::is_sp())
			{
				return;
			}

			utils::hook::call(0x1402EE843, get_string_index); // setText
			utils::hook::call(0x1402F01BA, get_string_index); // label
			utils::hook::jump(0x140310775, get_string_index); // precacheString
			utils::hook::call(0x1403FF9E0, get_string_index); // name of an agent
			utils::hook::call(0x14030B22D, get_lui_string_index); // luiNotifyEvent and luiNotifyEventExtraPlayer
			utils::hook::call(0x140323BEA, get_lui_string_index);
			utils::hook::call(0x140323C8C, get_lui_string_index);

			utils::hook::call(0x1402F6C05, set_strings_of_map_files_stub);
			utils::hook::call(0x14043BEB4, write_gamestate_stub);
			utils::hook::call(0x14043D887, is_left_out_of_gamestate_stub);
			utils::hook::call(0x14043D8C2, is_left_out_of_gamestate_stub);
			update_hud_elems_hook.create(0x1402F0C40, update_hud_elems_stub);

			command::add("hud_strings", print_usage);

			if (!game::environment::is_dedi())
			{
				scheduler::once([]
				{
					game::Dvar_RegisterBool("cl_replacedStrings", true, game::DVAR_FLAG_USERINFO | game::DVAR_FLAG_READ);
				}, scheduler::pipeline::main);

				utils::hook::call(0x140211645, parse_config_strings_stub);
				utils::hook::call(0x1402114B1, is_fixed_string_stub);
				utils::hook::call(0x1401FBAD1, is_fixed_string_stub);
				utils::hook::call(0x1401FBAF0, is_fixed_string_stub);
				utils::hook::call(0x1401FC74B, is_read_from_map_files_stub);
			}
		}
	};
}

REGISTER_COMPONENT(hud_strings::component)
