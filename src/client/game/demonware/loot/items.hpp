#pragma once

namespace demonware::loot
{
	// Item GUIDs the game itself knows (mp/statstable.csv)
	constexpr uint32_t supply_drop_token = 0x100019D;
	constexpr uint32_t advanced_drop_token = 0x100022C;

	enum class item_category
	{
		weapon,
		gear,
		reinforcement,
	};

	struct item
	{
		uint32_t id{};
		uint32_t rarity{}; // 0 enlisted, 1 professional, 2 elite
		item_category category{};
	};

	const std::vector<item>& get_items();
}
