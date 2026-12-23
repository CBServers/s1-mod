#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"
#include "game/ui_scripting/execution.hpp"

#include "scheduler.hpp"

#include <utils/hook.hpp>

// The 2026 menus and scripts use functions and dvars that only the 2026 exe has
namespace menu_functions
{
	namespace
	{
		constexpr size_t engine_function_count_sp = 406;
		constexpr size_t engine_function_count_mp = 430;
		constexpr size_t missing_function_count = 16;

		// The 2026 files have a second set for the Xbox app, these are the ones that match the original files
		constexpr auto* emblem_table = "mp/emblemsorbackings_steam.csv";
		constexpr auto* stats_table = "mp/statstable.csv";
		constexpr auto* unlock_table = "mp/unlocktable_steam.csv";

		int push_string(game::hks::lua_State* state, const std::string_view& value)
		{
			game::hks::hksi_lua_pushlstring(state, value.data(), static_cast<unsigned int>(value.size()));
			return 1;
		}

		int returns_zero(game::hks::lua_State* state)
		{
			*state->m_apistack.top++ = ui_scripting::script_value(0).get_raw();
			return 1;
		}

		int get_emblem_table_name(game::hks::lua_State* state)
		{
			return push_string(state, emblem_table);
		}

		int get_stats_table_name(game::hks::lua_State* state)
		{
			return push_string(state, stats_table);
		}

		int get_unlock_table_name(game::hks::lua_State* state)
		{
			return push_string(state, unlock_table);
		}

		// The last entry stays empty and ends the table
		game::hks::luaL_Reg engine_functions[engine_function_count_mp + missing_function_count + 1]{};
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			const auto returns_false = reinterpret_cast<game::hks::lua_function>(SELECT_VALUE(0x1400B4AB0, 0x1401086C0)); // IsPS4, IsXB3
			const auto returns_true = reinterpret_cast<game::hks::lua_function>(SELECT_VALUE(0x14035E2C0, 0x1401087E0)); // IsPC

			const game::hks::luaL_Reg missing_functions[missing_function_count] =
			{
				{"CheckGameLicense", returns_false},
				{"FetchEntitlements", returns_false},
				{"GetMPUnlockTableName", get_unlock_table_name},
				{"GetNumPurchasedArmoryMDLC", returns_zero},
				{"GetPlayercardEmblemTableName", get_emblem_table_name},
				{"GetStatsTableName", get_stats_table_name},
				{"IsFullscreenAllowed", returns_true},
				{"IsGDK", returns_false},
				{"IsGamepadPS4", returns_false},
				{"IsGamepadPS5", returns_false},
				{"IsSteam", returns_true},
				{"IsUbiConnect", returns_false},
				{"IsUbiConnectStreamingDevice", returns_false},
				{"OpenXboxApp", returns_false},
				{"SignInOnlyOnce", returns_false},
				{"UserCanAccessSPMenu", returns_true},
			};

			const auto* original = reinterpret_cast<const game::hks::luaL_Reg*>(SELECT_VALUE(0x1406A1D90, 0x14080F180));
			auto* end = std::copy_n(original, SELECT_VALUE(engine_function_count_sp, engine_function_count_mp), engine_functions);
			std::ranges::copy(missing_functions, end);

			utils::hook::inject(SELECT_VALUE(0x1400B96D6, 0x1401185F6) + 3, engine_functions);

			if (game::environment::is_sp())
			{
				return;
			}

			scheduler::once([]
			{
				game::Dvar_RegisterString("statsTableName", stats_table, game::DVAR_FLAG_READ);
				game::Dvar_RegisterString("mpUnlockTableName", unlock_table, game::DVAR_FLAG_READ);
			}, scheduler::pipeline::main);
		}
	};
}

REGISTER_COMPONENT(menu_functions::component)
