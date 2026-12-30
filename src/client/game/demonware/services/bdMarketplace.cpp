#include <std_include.hpp>
#include "../services.hpp"

#include "game/game.hpp"
#include "game/demonware/loot/drops.hpp"
#include "game/demonware/loot/items.hpp"
#include "steam/steam.hpp"

namespace demonware
{
	namespace
	{
		constexpr uint8_t lobby_push_message = 2;
		constexpr uint32_t push_item_update = 49;
		constexpr uint32_t push_balance_update = 52;
		constexpr uint8_t currency_xp = 1;
		constexpr size_t max_pushed_items = 6;
		constexpr size_t max_shown_drops = 3; // Of one type, the game asks for no more

		std::atomic<service_server*> push_server{};

		// The game finds the kind of drop and its id in this text
		std::string get_coupon_metadata(const loot::drop& drop)
		{
			const auto* kind = drop.type == loot::drop_type::advanced_supply_drop ? "MTXRewardRoll-" : "Drop-";
			return kind + std::to_string(drop.id);
		}

		std::shared_ptr<bdMarketplaceCoupon> make_coupon(const loot::drop& drop, const loot::coupon& coupon)
		{
			auto entry = std::make_shared<bdMarketplaceCoupon>();
			entry->coupon_id = coupon.id;
			entry->claimed = drop.claimed;
			entry->product_id = coupon.item_id;
			entry->metadata = get_coupon_metadata(drop);
			return entry;
		}

		std::vector<std::string> read_coupon_ids(byte_buffer* buffer)
		{
			uint32_t count{};
			buffer->read_uint32(&count);

			std::vector<std::string> ids{};
			std::string id{};
			while (ids.size() < count && buffer->read_string(&id))
			{
				ids.push_back(id);
			}

			return ids;
		}

		bdMarketplaceItem make_item(const loot::inventory& data, const uint32_t id)
		{
			bdMarketplaceItem entry;
			entry.item_id = id;

			const auto item = data.items.find(id);
			if (item != data.items.end())
			{
				entry.quantity = item->second.quantity;
				entry.mod_date_time = item->second.mod_date_time;
				entry.data = item->second.data;
			}

			return entry;
		}

		byte_buffer create_push(const uint32_t type)
		{
			bdUserAccountID owner;
			owner.user_id = steam::SteamUser()->GetSteamID().bits;

			byte_buffer buffer;
			buffer.write_uint32(type);
			owner.serialize(&buffer);
			return buffer;
		}

		bdMarketplaceBalance make_xp_balance(const loot::inventory& data)
		{
			bdMarketplaceBalance balance;
			balance.currency_id = currency_xp;
			balance.value = data.redeemed_xp;
			return balance;
		}

		void send_push(byte_buffer& buffer)
		{
			if (auto* server = push_server.load())
			{
				server->create_message(lobby_push_message)->send(&buffer, true);
			}
		}

		bool has_coupon(const loot::drop& drop, const std::vector<std::string>& ids)
		{
			return std::ranges::any_of(drop.coupons, [&](const loot::coupon& coupon)
			{
				return std::ranges::find(ids, coupon.id) != ids.end();
			});
		}
	}

	bdMarketplace::bdMarketplace() : service(80, "bdMarketplace")
	{
		this->register_task(42, &bdMarketplace::unk42);
		this->register_task(49, &bdMarketplace::unk49);
		this->register_task(60, &bdMarketplace::unk60);
		this->register_task(130, &bdMarketplace::get_balance);
		this->register_task(131, &bdMarketplace::get_products);
		this->register_task(146, &bdMarketplace::consume_items);
		this->register_task(150, &bdMarketplace::claim_coupons);
		this->register_task(155, &bdMarketplace::redeem_coupons);
		this->register_task(163, &bdMarketplace::set_item_data);
		this->register_task(165, &bdMarketplace::get_inventory);
		this->register_task(193, &bdMarketplace::get_coupon_batches);
		this->register_task(194, &bdMarketplace::get_claimed_coupons);
		this->register_task(195, &bdMarketplace::get_pending_coupons);
		this->register_task(197, &bdMarketplace::redeem_item);
	}

	void bdMarketplace::push_items(const std::vector<uint32_t>& ids)
	{
		const auto data = loot::get_inventory();

		for (size_t first = 0; first < ids.size(); first += max_pushed_items)
		{
			const auto count = std::min(ids.size() - first, max_pushed_items);

			auto buffer = create_push(push_item_update);
			buffer.write_string("0123456789ABCDE"); // Transaction id
			buffer.write_uint32(static_cast<uint32_t>(count));
			for (size_t i = first; i < first + count; ++i)
			{
				make_item(data, ids[i]).serialize(&buffer);
			}
			send_push(buffer);
		}
	}

	void bdMarketplace::unk42(service_server* server, byte_buffer* /*buffer*/) const
	{
		// TODO:
		auto reply = server->create_reply(this->task_id());
		reply->send();
	}

	void bdMarketplace::unk49(service_server* server, byte_buffer* /*buffer*/) const
	{
		// TODO:
		auto reply = server->create_reply(this->task_id());
		reply->send();
	}

	void bdMarketplace::unk60(service_server* server, byte_buffer* /*buffer*/) const
	{
		// TODO:
		auto reply = server->create_reply(this->task_id());
		reply->send();
	}

	void bdMarketplace::get_balance(service_server* server, byte_buffer* /*buffer*/) const
	{
		auto reply = server->create_reply(this->task_id());
		reply->add(new bdMarketplaceBalance(make_xp_balance(loot::get_inventory())));
		reply->send();
	}

	void bdMarketplace::get_products(service_server* server, byte_buffer* buffer) const
	{
		std::string title;
		uint16_t max_results{};
		uint32_t count{};
		buffer->read_string(&title);
		buffer->read_uint16(&max_results);
		buffer->read_uint32(&count);

		auto reply = server->create_reply(this->task_id());
		for (uint32_t i = 0; i < std::min<uint32_t>(count, max_results); ++i)
		{
			// Every drop item is its own product
			auto* product = new bdMarketplaceProduct;
			if (!buffer->read_uint32(&product->product_id))
			{
				delete product;
				break;
			}

			product->item_id = product->product_id;
			reply->add(product);
		}
		reply->send();
	}

	void bdMarketplace::consume_items(service_server* server, byte_buffer* buffer) const
	{
		std::string title;
		uint32_t count{};
		buffer->read_string(&title);
		buffer->read_uint32(&count);

		const auto saved = loot::update_inventory([&](loot::inventory& data)
		{
			for (uint32_t i = 0; i < count; ++i)
			{
				uint32_t item_id{};
				uint32_t quantity{};
				if (!buffer->read_uint32(&item_id) || !buffer->read_uint32(&quantity) || !data.remove_item(item_id, quantity))
				{
					return false;
				}
			}

			return count > 0;
		});

		// No item update: the game counts down itself and crashes when the item is already gone
		server->create_reply(this->task_id(), saved ? game::BD_NO_ERROR : game::BD_MARKETPLACE_ERROR)->send();
	}

	void bdMarketplace::redeem_item(service_server* server, byte_buffer* buffer) const
	{
		std::string title;
		uint32_t item_id{};
		unsigned char kind{};
		uint32_t currency{};
		buffer->read_string(&title);
		buffer->read_uint32(&item_id);
		buffer->read_byte(&kind);
		buffer->read_uint32(&currency);

		const auto item = std::ranges::find(loot::get_items(), item_id, &loot::item::id);
		const auto value = item != loot::get_items().end() ? game::LootConfig_GetRedeemValue(item->rarity, currency_xp) : 0;
		const auto saved = currency == currency_xp && value > 0 && loot::update_inventory([&](loot::inventory& data)
		{
			data.redeemed_xp += value;
			return data.remove_item(item_id, 1);
		});

		server->create_reply(this->task_id(), saved ? game::BD_NO_ERROR : game::BD_MARKETPLACE_ERROR)->send();

		if (saved)
		{
			auto balance = make_xp_balance(loot::get_inventory());
			auto push = create_push(push_balance_update);
			push.write_uint32(1);
			balance.serialize(&push);
			send_push(push);

			push_items({item_id});
		}
	}

	void bdMarketplace::claim_coupons(service_server* server, byte_buffer* buffer) const
	{
		std::string title;
		buffer->read_string(&title);
		const auto ids = read_coupon_ids(buffer);

		std::vector<std::shared_ptr<bdMarketplaceCoupon>> claimed{};
		const auto saved = loot::update_inventory([&](loot::inventory& data)
		{
			for (auto& drop : data.drops)
			{
				if (!has_coupon(drop, ids))
				{
					continue;
				}

				drop.claimed = true;
				for (const auto& coupon : drop.coupons)
				{
					claimed.push_back(make_coupon(drop, coupon));
				}
			}

			return !claimed.empty();
		});

		auto reply = server->create_reply(this->task_id(), saved ? game::BD_NO_ERROR : game::BD_MARKETPLACE_ERROR);
		for (const auto& coupon : claimed)
		{
			reply->add(coupon);
		}
		reply->send();
	}

	void bdMarketplace::redeem_coupons(service_server* server, byte_buffer* buffer) const
	{
		std::string title;
		buffer->read_string(&title);
		const auto ids = read_coupon_ids(buffer);

		std::vector<uint32_t> items{};
		loot::drop_type type{};
		size_t drops_left{};
		const auto saved = loot::update_inventory([&](loot::inventory& data)
		{
			for (auto& drop : data.drops)
			{
				if (has_coupon(drop, ids))
				{
					type = drop.type;
				}

				std::erase_if(drop.coupons, [&](const loot::coupon& coupon)
				{
					if (std::ranges::find(ids, coupon.id) == ids.end())
					{
						return false;
					}

					data.add_item(coupon.item_id, 1);
					items.push_back(coupon.item_id);
					return true;
				});
			}

			std::erase_if(data.drops, [](const loot::drop& drop)
			{
				return drop.coupons.empty();
			});

			drops_left = std::ranges::count(data.drops, type, &loot::drop::type);

			return !items.empty();
		});

		server->create_reply(this->task_id(), saved ? game::BD_NO_ERROR : game::BD_MARKETPLACE_ERROR)->send();

		if (saved)
		{
			push_items(items);

			// The game was only told about the oldest ones
			if (drops_left >= max_shown_drops)
			{
				loot::refresh_drops(type);
			}
		}
	}

	void bdMarketplace::set_item_data(service_server* server, byte_buffer* buffer) const
	{
		std::string title;
		bdUserAccountID owner;
		uint32_t item_id{};
		std::string data;
		buffer->read_string(&title);
		buffer->read_uint64(&owner.user_id);
		buffer->read_string(&owner.user_type);
		buffer->read_uint32(&item_id);

		const auto saved = buffer->read_blob(&data) && loot::update_inventory([&](loot::inventory& inventory)
		{
			const auto item = inventory.items.find(item_id);
			if (item == inventory.items.end())
			{
				return false;
			}

			// Most of the 64 bytes are always zero
			data.erase(data.find_last_not_of('\0') + 1);
			item->second.data = data;
			return true;
		});

		server->create_reply(this->task_id(), saved ? game::BD_NO_ERROR : game::BD_MARKETPLACE_ERROR)->send();
	}

	void bdMarketplace::get_inventory(service_server* server, byte_buffer* buffer) const
	{
		push_server = server;

		std::string title;
		uint32_t page{};
		uint32_t page_size{};
		buffer->read_string(&title);
		buffer->read_uint32(&page);
		buffer->read_uint32(&page_size);

		auto reply = server->create_reply(this->task_id());

		const auto data = loot::get_inventory();
		const auto first = page ? static_cast<size_t>(page - 1) * page_size : 0;

		size_t index = 0;
		for (const auto& id : data.items | std::views::keys)
		{
			if (index >= first && index < first + page_size)
			{
				auto entry = std::make_shared<bdMarketplaceItem>(make_item(data, id));
				entry->owner = bdUserAccountID{};
				reply->add(entry);
			}

			++index;
		}

		reply->send();
	}

	void bdMarketplace::get_coupon_batches(service_server* server, byte_buffer* buffer) const
	{
		std::string title;
		uint16_t max_results{};
		uint32_t type{};
		buffer->read_string(&title);
		buffer->read_uint16(&max_results);
		buffer->read_uint32(&type);

		auto reply = server->create_reply(this->task_id());

		uint32_t count = 0;
		for (const auto& drop : loot::get_inventory().drops)
		{
			if (static_cast<uint32_t>(drop.type) != type || count >= max_results)
			{
				continue;
			}

			auto* batch = new bdMarketplaceCouponBatch;
			batch->coupon_type = type;
			batch->batch_id = drop.id;
			(drop.claimed ? batch->claimed_count : batch->pending_count) = static_cast<uint32_t>(drop.coupons.size());
			reply->add(batch);
			++count;
		}

		reply->send();
	}

	void bdMarketplace::get_claimed_coupons(service_server* server, byte_buffer* buffer) const
	{
		this->send_coupons(server, buffer, true);
	}

	void bdMarketplace::get_pending_coupons(service_server* server, byte_buffer* buffer) const
	{
		this->send_coupons(server, buffer, false);
	}

	void bdMarketplace::send_coupons(service_server* server, byte_buffer* buffer, const bool claimed) const
	{
		std::string title;
		uint16_t max_results{};
		uint32_t count{};
		buffer->read_string(&title);
		buffer->read_uint16(&max_results);
		buffer->read_uint32(&count);

		auto reply = server->create_reply(this->task_id());

		const auto drops = loot::get_inventory().drops;
		for (uint32_t i = 0; i < count; ++i)
		{
			uint32_t type{};
			uint64_t batch_id{};
			if (!buffer->read_uint32(&type) || !buffer->read_uint64(&batch_id))
			{
				break;
			}

			const auto drop = std::ranges::find(drops, batch_id, &loot::drop::id);
			if (drop == drops.end() || drop->claimed != claimed)
			{
				continue;
			}

			for (const auto& coupon : drop->coupons)
			{
				reply->add(make_coupon(*drop, coupon));
			}
		}

		reply->send();
	}
}
