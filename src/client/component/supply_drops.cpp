#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "game/game.hpp"
#include "game/demonware/loot/drops.hpp"

#include "command.hpp"
#include "console.hpp"
#include "scheduler.hpp"

namespace supply_drops
{
	namespace
	{
		using demonware::loot::drop_type;

		constexpr auto default_time_per_drop = 45 * 60;
		constexpr auto save_interval = 1min;
		constexpr auto max_frame_time = 5s; // Longer than this is a hang or a PC that slept

		constexpr auto endless_drop_count = 3; // The most the game shows of one kind

		const game::dvar_t* cg_endless_supply_drops;
		const game::dvar_t* loot_earn_time;

		std::chrono::milliseconds unsaved_time{};
		std::optional<std::chrono::steady_clock::time_point> last_update{};

		// The game's own test: online, and not a private match, Combat Readiness, Exo Survival or Zombies
		bool is_in_rewarded_match()
		{
			return *game::mp::connectionState == game::CA_ACTIVE && !game::VirtualLobby_Loaded() && game::LootService_IsEnabled();
		}

		void update_packages()
		{
			if (!game::VirtualLobby_Loaded())
			{
				// The game itself waits for the end of the match
				if (is_in_rewarded_match())
				{
					game::Inventory_SendWaitingRequests();
				}

				return;
			}

			// The card only comes up in a match, so without this the drop would stay hidden until the next one
			for (auto i = 0; i < 12; ++i)
			{
				if (game::mp::supplyPackages[i].id != 0 && game::mp::supplyPackages[i].state == 1)
				{
					game::LootService_PresentSupplyPackage(0, i, 0, false);
				}
			}
		}

		void add_play_time(const uint32_t seconds)
		{
			auto is_drop_due = false;
			const auto saved = demonware::loot::update_inventory([&](demonware::loot::inventory& data)
			{
				const auto needed = static_cast<uint32_t>(loot_earn_time->current.integer);

				data.play_time += seconds;
				is_drop_due = data.play_time >= needed;
				if (is_drop_due)
				{
					data.play_time %= needed;
				}

				return true;
			});

			if (saved && is_drop_due)
			{
				demonware::loot::give_drop(drop_type::supply_drop);
			}
		}

		void save_play_time()
		{
			const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(unsaved_time);
			if (seconds == 0s)
			{
				return;
			}

			unsaved_time -= seconds;

			scheduler::once([seconds]
			{
				add_play_time(static_cast<uint32_t>(seconds.count()));
			}, scheduler::pipeline::async);
		}

		// Advanced ones, because the game stacks them on one card and never blocks them when the armory is full
		void refill_endless_drops()
		{
			if (!cg_endless_supply_drops->current.enabled || !game::VirtualLobby_Loaded())
			{
				return;
			}

			const auto drops = demonware::loot::get_inventory().drops;
			for (auto i = std::ranges::count(drops, drop_type::advanced_supply_drop, &demonware::loot::drop::type); i < endless_drop_count; ++i)
			{
				if (!demonware::loot::give_drop(drop_type::advanced_supply_drop))
				{
					return;
				}
			}
		}

		void update_play_time()
		{
			if (!is_in_rewarded_match())
			{
				last_update.reset();
				save_play_time();
				return;
			}

			const auto now = std::chrono::steady_clock::now();
			const auto elapsed = now - std::exchange(last_update, now).value_or(now);
			if (elapsed < max_frame_time)
			{
				unsaved_time += std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
			}

			if (unsaved_time >= save_interval)
			{
				save_play_time();
			}
		}
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (!game::environment::is_mp())
			{
				return;
			}

			cg_endless_supply_drops = game::Dvar_RegisterBool("cg_endlessSupplyDrops", false, game::DVAR_FLAG_SAVED);
			loot_earn_time = game::Dvar_RegisterInt("loot_earnTime", default_time_per_drop, 60, 24 * 60 * 60, game::DVAR_FLAG_SAVED); // Seconds in matches per drop

			scheduler::loop(update_play_time, scheduler::pipeline::main, 1s);
			scheduler::loop(update_packages, scheduler::pipeline::main, 1s);
			scheduler::loop(refill_endless_drops, scheduler::pipeline::async, 1s);

			command::add("giveSupplyDrop", [](const command::params& params)
			{
				const auto is_advanced = params.size() > 1 && params.get(1) == "advanced"s;
				if (!demonware::loot::give_drop(is_advanced ? drop_type::advanced_supply_drop : drop_type::supply_drop))
				{
					console::error("Could not save the supply drop\n");
				}
			});
		}
	};
}

REGISTER_COMPONENT(supply_drops::component)
