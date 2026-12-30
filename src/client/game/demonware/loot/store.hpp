#pragma once

namespace demonware::loot
{
	// Values are the coupon types of the Demonware marketplace
	enum class drop_type : uint32_t
	{
		supply_drop = 1,
		advanced_supply_drop = 4,
	};

	struct coupon
	{
		std::string id{};
		uint32_t item_id{};
	};

	struct drop
	{
		uint64_t id{};
		drop_type type{};
		bool claimed{}; // Unclaimed drops still wait for the in-game notice
		std::vector<coupon> coupons{};
	};

	struct owned_item
	{
		uint32_t quantity{};
		uint32_t mod_date_time{};
		std::string data{}; // The game keeps the "already seen" mark in here
	};

	struct inventory
	{
		std::vector<drop> drops{};
		std::map<uint32_t, owned_item> items{};
		uint32_t redeemed_xp{}; // All XP ever gained from redeeming items
		uint32_t play_time{}; // Seconds towards the next supply drop

		void add_item(uint32_t item_id, uint32_t quantity);
		bool remove_item(uint32_t item_id, uint32_t quantity);
	};

	inventory get_inventory();

	// Applies the change only when the callback returns true and loot.json could be saved
	bool update_inventory(const std::function<bool(inventory&)>& callback);
}
