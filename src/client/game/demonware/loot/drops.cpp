#include <std_include.hpp>
#include "drops.hpp"
#include "items.hpp"

#include "../services.hpp"

#include "component/scheduler.hpp"
#include "game/game.hpp"

#include <utils/cryptography.hpp>
#include <utils/string.hpp>

#include <numeric>

namespace demonware::loot
{
	namespace
	{
		using weights = std::initializer_list<uint32_t>;

		// Percent for 1, 2 and 3 items; averages the published 1.73 items per drop
		constexpr weights supply_drop_item_count = {45, 37, 18};

		// Percent for enlisted, professional and elite
		constexpr weights supply_drop_rarity = {55, 30, 15};
		constexpr weights advanced_drop_rarity = {46, 37, 17};

		// Percent for weapon and gear
		constexpr weights supply_drop_category = {44, 56};
		constexpr weights advanced_drop_category = {35, 65};

		constexpr uint32_t advanced_drop_item_count = 3;

		uint32_t roll_below(const uint32_t limit)
		{
			return utils::cryptography::random::get_integer() % limit;
		}

		uint32_t roll_index(const weights chances)
		{
			auto roll = roll_below(std::accumulate(chances.begin(), chances.end(), 0u));

			uint32_t index = 0;
			for (const auto chance : chances)
			{
				if (roll < chance)
				{
					break;
				}

				roll -= chance;
				++index;
			}

			return index;
		}

		coupon make_coupon(const uint32_t item_id)
		{
			std::string data(16, '\0');
			utils::cryptography::random::get_data(data.data(), data.size());
			return {utils::cryptography::base64::encode(data), item_id};
		}

		std::optional<uint32_t> roll_item(const item_category category, const uint32_t rarity, const std::vector<uint32_t>& taken)
		{
			std::vector<uint32_t> pool{};
			for (const auto& entry : get_items())
			{
				// Legendary and retired items count as elite
				if (entry.category == category && std::min(entry.rarity, 2u) == rarity &&
					std::ranges::find(taken, entry.id) == taken.end())
				{
					pool.push_back(entry.id);
				}
			}

			if (pool.empty())
			{
				return std::nullopt;
			}

			return pool[roll_below(static_cast<uint32_t>(pool.size()))];
		}

		// Some rewards in the challenge table are placeholders the original server swapped for something else
		bool is_known_item(const uint32_t item_id)
		{
			constexpr auto item_id_column = 49;
			const auto* table = game::DB_FindXAssetHeader(game::ASSET_TYPE_STRINGTABLE, "mp/statstable.csv", 1).stringTable;
			const auto* match = game::StringTable_Lookup(table, item_id_column, utils::string::va("0x%x", item_id), item_id_column);
			return match && *match;
		}

		std::vector<uint32_t> roll_items(const drop_type type)
		{
			const auto is_advanced = type == drop_type::advanced_supply_drop;
			const auto count = is_advanced ? advanced_drop_item_count : roll_index(supply_drop_item_count) + 1;

			std::vector<uint32_t> items{};
			for (uint32_t i = 0; i < count; ++i)
			{
				auto category = static_cast<item_category>(roll_index(is_advanced ? advanced_drop_category : supply_drop_category));
				auto rarity = roll_index(is_advanced ? advanced_drop_rarity : supply_drop_rarity);

				// An advanced drop guarantees a weapon and something better than enlisted
				if (is_advanced && i == 0)
				{
					category = item_category::weapon;
				}
				else if (is_advanced && i == 1)
				{
					rarity = std::max(rarity, 1u);
				}

				if (const auto item = roll_item(category, rarity, items))
				{
					items.push_back(*item);
				}
			}

			return items;
		}
	}

	drop roll_drop(const drop_type type)
	{
		drop result{};
		result.type = type;

		// The game reads the id as an unsigned decimal number and treats zero as empty
		utils::cryptography::random::get_data(&result.id, sizeof(result.id));
		result.id = (result.id >> 1) | 1;

		for (const auto item : roll_items(type))
		{
			result.coupons.push_back(make_coupon(item));
		}

		return result;
	}

	void refresh_drops(const drop_type type)
	{
		scheduler::once([type]
		{
			constexpr auto fetch_advanced_drops = 20;
			constexpr auto fetch_supply_drops = 21;

			// The original server's push message is no use here: it only updates drops the game already knows
			game::Inventory_FetchDrops(0, type == drop_type::advanced_supply_drop ? fetch_advanced_drops : fetch_supply_drops, false);
		}, scheduler::pipeline::main);
	}

	bool give_drop(const drop_type type)
	{
		const auto result = roll_drop(type);
		if (result.coupons.empty())
		{
			return false;
		}

		const auto saved = update_inventory([&](inventory& data)
		{
			data.drops.push_back(result);
			return true;
		});

		if (saved)
		{
			refresh_drops(type);
		}

		return saved;
	}

	void give_challenge_rewards(std::vector<uint32_t> challenges)
	{
		scheduler::once([challenges = std::move(challenges)]
		{
			std::vector<uint32_t> items{};
			for (const auto challenge : challenges)
			{
				const auto reward = game::LiveStorage_GetChallengeRewardItem(challenge);
				if (reward == supply_drop_token)
				{
					give_drop(drop_type::supply_drop);
				}
				else if (reward == advanced_drop_token)
				{
					give_drop(drop_type::advanced_supply_drop);
				}
				else if (reward != 0 && is_known_item(reward))
				{
					items.push_back(reward);
				}
			}

			const auto saved = update_inventory([&](inventory& data)
			{
				for (const auto item : items)
				{
					data.add_item(item, 1);
				}

				return !items.empty();
			});

			if (saved)
			{
				std::ranges::sort(items);
				items.erase(std::ranges::unique(items).begin(), items.end());
				bdMarketplace::push_items(items);
			}
		}, scheduler::pipeline::main);
	}
}
