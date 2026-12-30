#include <std_include.hpp>
#include "items.hpp"

#include "component/filesystem.hpp"
#include "resource.hpp"

#include <utils/nt.hpp>
#include <utils/string.hpp>

namespace demonware::loot
{
	namespace
	{
		item_category get_category(const std::string& name)
		{
			if (name.starts_with("iw5_"))
			{
				return item_category::weapon;
			}

			if (name.starts_with("reinforcement") || name.starts_with("double"))
			{
				return item_category::reinforcement;
			}

			return item_category::gear;
		}

		std::vector<item> load_items()
		{
			constexpr auto* path = "dw/lootConfig_tu22.csv";
			const auto data = filesystem::exists(path) ? filesystem::read_file(path) : utils::nt::load_resource(DW_LOOT_CONFIG);

			std::vector<item> items{};
			for (auto& line : utils::string::split(data, '\n'))
			{
				if (line.ends_with('\r'))
				{
					line.pop_back();
				}

				// name, unused, id, rarity, production level
				const auto columns = utils::string::split(line, ',');
				if (columns.size() < 5 || !columns[2].starts_with("0x") || columns[4] == "Never")
				{
					continue;
				}

				item entry{};
				entry.id = std::strtoul(columns[2].data(), nullptr, 16);
				entry.rarity = std::strtoul(columns[3].data(), nullptr, 10);
				entry.category = get_category(columns[0]);
				items.push_back(entry);
			}

			return items;
		}
	}

	const std::vector<item>& get_items()
	{
		static const auto items = load_items();
		return items;
	}
}
