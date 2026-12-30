#pragma once

#include "../loot/store.hpp"

namespace demonware
{
	class bdMarketplace final : public service
	{
	public:
		bdMarketplace();

		// Tells the game about new quantities of these items
		static void push_items(const std::vector<uint32_t>& ids);

	private:
		void unk42(service_server* server, byte_buffer* buffer) const;
		void unk49(service_server* server, byte_buffer* buffer) const;
		void unk60(service_server* server, byte_buffer* buffer) const;
		void get_balance(service_server* server, byte_buffer* buffer) const;
		void get_products(service_server* server, byte_buffer* buffer) const;
		void consume_items(service_server* server, byte_buffer* buffer) const;
		void redeem_item(service_server* server, byte_buffer* buffer) const;
		void claim_coupons(service_server* server, byte_buffer* buffer) const;
		void redeem_coupons(service_server* server, byte_buffer* buffer) const;
		void set_item_data(service_server* server, byte_buffer* buffer) const;
		void get_inventory(service_server* server, byte_buffer* buffer) const;
		void get_coupon_batches(service_server* server, byte_buffer* buffer) const;
		void get_claimed_coupons(service_server* server, byte_buffer* buffer) const;
		void get_pending_coupons(service_server* server, byte_buffer* buffer) const;

		void send_coupons(service_server* server, byte_buffer* buffer, bool claimed) const;
	};
}
