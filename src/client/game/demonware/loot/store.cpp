#include <std_include.hpp>
#include "store.hpp"

#include "../services.hpp"

#include <utils/concurrency.hpp>
#include <utils/cryptography.hpp>
#include <utils/io.hpp>

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

namespace demonware::loot
{
	namespace
	{
		struct loot_state
		{
			bool loaded = false;
			bool reported_error = false;
			inventory data{};
		};

		utils::concurrency::container<loot_state>& get_state()
		{
			static utils::concurrency::container<loot_state> state;
			return state;
		}

		std::string get_loot_path()
		{
			return bdStorage::get_user_file_path("loot.json");
		}

		bool read_uint(const rapidjson::Value& object, const char* key, uint32_t& out)
		{
			const auto member = object.FindMember(key);
			if (member == object.MemberEnd() || !member->value.IsUint())
			{
				return false;
			}

			out = member->value.GetUint();
			return true;
		}

		const rapidjson::Value* find_array(const rapidjson::Value& object, const char* key)
		{
			const auto member = object.FindMember(key);
			return member != object.MemberEnd() && member->value.IsArray() ? &member->value : nullptr;
		}

		std::optional<drop> parse_drop(const rapidjson::Value& value)
		{
			if (!value.IsObject())
			{
				return std::nullopt;
			}

			drop result{};
			uint32_t type{};
			const auto id = value.FindMember("Id");
			const auto claimed = value.FindMember("Claimed");
			const auto* coupons = find_array(value, "Coupons");
			if (id == value.MemberEnd() || !id->value.IsUint64() || claimed == value.MemberEnd() || !claimed->value.IsBool() ||
				!read_uint(value, "Type", type) || !coupons)
			{
				return std::nullopt;
			}

			result.id = id->value.GetUint64();
			result.type = static_cast<drop_type>(type);
			result.claimed = claimed->value.GetBool();

			for (const auto& entry : coupons->GetArray())
			{
				coupon item{};
				if (!entry.IsObject() || !entry.HasMember("Id") || !entry["Id"].IsString() || !read_uint(entry, "Item", item.item_id))
				{
					return std::nullopt;
				}

				item.id = entry["Id"].GetString();
				result.coupons.push_back(std::move(item));
			}

			return result;
		}

		std::optional<inventory> parse_inventory(const std::string& data)
		{
			rapidjson::Document doc;
			doc.Parse(data.data(), data.size());
			if (doc.HasParseError() || !doc.IsObject())
			{
				return std::nullopt;
			}

			inventory result{};
			const auto* drops = find_array(doc, "Drops");
			const auto* items = find_array(doc, "Items");
			if (!drops || !items || !read_uint(doc, "PlayTime", result.play_time))
			{
				return std::nullopt;
			}

			read_uint(doc, "RedeemedXp", result.redeemed_xp);

			for (const auto& entry : drops->GetArray())
			{
				auto parsed = parse_drop(entry);
				if (!parsed)
				{
					return std::nullopt;
				}

				result.drops.push_back(std::move(*parsed));
			}

			for (const auto& entry : items->GetArray())
			{
				uint32_t id{};
				owned_item item{};
				if (!entry.IsObject() || !read_uint(entry, "Id", id) || !read_uint(entry, "Quantity", item.quantity) ||
					!read_uint(entry, "ModDateTime", item.mod_date_time))
				{
					return std::nullopt;
				}

				const auto item_data = entry.FindMember("Data");
				if (item_data != entry.MemberEnd() && item_data->value.IsString())
				{
					item.data = utils::cryptography::base64::decode(item_data->value.GetString());
				}

				result.items[id] = std::move(item);
			}

			return result;
		}

		std::string serialize_inventory(const inventory& data)
		{
			rapidjson::StringBuffer buffer;
			rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);

			writer.StartObject();
			writer.Key("PlayTime");
			writer.Uint(data.play_time);
			writer.Key("RedeemedXp");
			writer.Uint(data.redeemed_xp);

			writer.Key("Drops");
			writer.StartArray();
			for (const auto& entry : data.drops)
			{
				writer.StartObject();
				writer.Key("Id");
				writer.Uint64(entry.id);
				writer.Key("Type");
				writer.Uint(static_cast<uint32_t>(entry.type));
				writer.Key("Claimed");
				writer.Bool(entry.claimed);
				writer.Key("Coupons");
				writer.StartArray();
				for (const auto& item : entry.coupons)
				{
					writer.StartObject();
					writer.Key("Id");
					writer.String(item.id.data(), static_cast<rapidjson::SizeType>(item.id.size()));
					writer.Key("Item");
					writer.Uint(item.item_id);
					writer.EndObject();
				}
				writer.EndArray();
				writer.EndObject();
			}
			writer.EndArray();

			writer.Key("Items");
			writer.StartArray();
			for (const auto& [id, item] : data.items)
			{
				writer.StartObject();
				writer.Key("Id");
				writer.Uint(id);
				writer.Key("Quantity");
				writer.Uint(item.quantity);
				writer.Key("ModDateTime");
				writer.Uint(item.mod_date_time);
				if (!item.data.empty())
				{
					writer.Key("Data");
					writer.String(utils::cryptography::base64::encode(item.data).data());
				}
				writer.EndObject();
			}
			writer.EndArray();
			writer.EndObject();

			return {buffer.GetString(), buffer.GetSize()};
		}

		// A crash while writing must not cost the player their loot
		bool save_inventory(const inventory& data)
		{
			const auto path = get_loot_path();
			const auto temp_path = path + ".tmp";
			return utils::io::write_file(temp_path, serialize_inventory(data)) &&
				MoveFileExA(temp_path.data(), path.data(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
		}

		bool set_aside_bad_file(const std::string& path)
		{
			auto target = path + ".bad";
			for (auto i = 1; utils::io::file_exists(target); ++i)
			{
				target = path + ".bad" + std::to_string(i);
			}

			if (!utils::io::move_file(path, target))
			{
				return false;
			}

			printf("[DW]: [loot]: %s is corrupt; kept it as %s and started an empty one\n", path.data(), target.data());
			return true;
		}

		// While this fails nothing is saved, so a file we can't read is never overwritten
		bool ensure_loaded(loot_state& state)
		{
			if (state.loaded)
			{
				return true;
			}

			const auto path = get_loot_path();

			std::error_code error{};
			const auto exists = std::filesystem::exists(path, error);
			if (!error && !exists)
			{
				state.loaded = true;
				return true;
			}

			std::string data{};
			if (!error && utils::io::read_file(path, &data))
			{
				auto parsed = parse_inventory(data);
				if (parsed || set_aside_bad_file(path))
				{
					state.data = parsed ? std::move(*parsed) : inventory{};
					state.loaded = true;
					return true;
				}
			}

			if (!std::exchange(state.reported_error, true))
			{
				printf("[DW]: [loot]: can't read %s, so loot is not saved\n", path.data());
			}

			return false;
		}
	}

	void inventory::add_item(const uint32_t item_id, const uint32_t quantity)
	{
		auto& item = this->items[item_id];
		item.quantity += quantity;
		item.mod_date_time = static_cast<uint32_t>(time(nullptr));
	}

	bool inventory::remove_item(const uint32_t item_id, const uint32_t quantity)
	{
		const auto entry = this->items.find(item_id);
		if (quantity == 0 || entry == this->items.end() || entry->second.quantity < quantity)
		{
			return false;
		}

		entry->second.quantity -= quantity;
		if (entry->second.quantity == 0)
		{
			this->items.erase(entry);
		}

		return true;
	}

	inventory get_inventory()
	{
		return get_state().access<inventory>([](loot_state& state)
		{
			ensure_loaded(state);
			return state.data;
		});
	}

	bool update_inventory(const std::function<bool(inventory&)>& callback)
	{
		return get_state().access<bool>([&](loot_state& state)
		{
			if (!ensure_loaded(state))
			{
				return false;
			}

			auto data = state.data;
			if (!callback(data) || !save_inventory(data))
			{
				return false;
			}

			state.data = std::move(data);
			return true;
		});
	}
}
