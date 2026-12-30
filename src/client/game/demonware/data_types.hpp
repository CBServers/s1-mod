#pragma once

#include "byte_buffer.hpp"

namespace demonware
{
	class bdTaskResult
	{
	public:
		virtual ~bdTaskResult() = default;

		virtual void serialize(byte_buffer*)
		{
		}

		virtual void deserialize(byte_buffer*)
		{
		}
	};

	class bdFileData final : public bdTaskResult
	{
	public:
		std::string file_data;

		explicit bdFileData(std::string buffer) : file_data(std::move(buffer))
		{
		}

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_blob(this->file_data);
		}

		void deserialize(byte_buffer* buffer) override
		{
			buffer->read_blob(&this->file_data);
		}
	};

	class bdFileInfo final : public bdTaskResult
	{
	public:
		uint64_t file_id;
		uint32_t create_time;
		uint32_t modified_time;
		bool priv;
		uint64_t owner_id;
		std::string filename;
		uint32_t file_size;

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_uint32(this->file_size);
			buffer->write_uint64(this->file_id);
			buffer->write_uint32(this->create_time);
			buffer->write_uint32(this->modified_time);
			buffer->write_bool(this->priv);
			buffer->write_uint64(this->owner_id);
			buffer->write_string(this->filename);
		}

		void deserialize(byte_buffer* buffer) override
		{
			buffer->read_uint32(&this->file_size);
			buffer->read_uint64(&this->file_id);
			buffer->read_uint32(&this->create_time);
			buffer->read_uint32(&this->modified_time);
			buffer->read_bool(&this->priv);
			buffer->read_uint64(&this->owner_id);
			buffer->read_string(&this->filename);
		}
	};

	class bdTimeStamp final : public bdTaskResult
	{
	public:
		uint32_t unix_time;

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_uint32(this->unix_time);
		}

		void deserialize(byte_buffer* buffer) override
		{
			buffer->read_uint32(&this->unix_time);
		}
	};

	class bdDMLInfo : public bdTaskResult
	{
	public:
		std::string country_code; // Char [3]
		std::string country; // Char [65]
		std::string region; // Char [65]
		std::string city; // Char [129]
		float latitude;
		float longitude;

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_string(this->country_code);
			buffer->write_string(this->country);
			buffer->write_string(this->region);
			buffer->write_string(this->city);
			buffer->write_float(this->latitude);
			buffer->write_float(this->longitude);
		}

		void deserialize(byte_buffer* buffer) override
		{
			buffer->read_string(&this->country_code);
			buffer->read_string(&this->country);
			buffer->read_string(&this->region);
			buffer->read_string(&this->city);
			buffer->read_float(&this->latitude);
			buffer->read_float(&this->longitude);
		}
	};

	class bdDMLRawData final : public bdDMLInfo
	{
	public:
		uint32_t asn; // Autonomous System Number.
		std::string timezone;

		void serialize(byte_buffer* buffer) override
		{
			bdDMLInfo::serialize(buffer);

			buffer->write_uint32(this->asn);
			buffer->write_string(this->timezone);
		}

		void deserialize(byte_buffer* buffer) override
		{
			bdDMLInfo::deserialize(buffer);

			buffer->read_uint32(&this->asn);
			buffer->read_string(&this->timezone);
		}
	};

	class bdUserAccountID final : public bdTaskResult
	{
	public:
		uint64_t user_id{};
		std::string user_type = "steam"; // Char [10]

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_uint64(this->user_id);
			buffer->write_string(this->user_type);
		}
	};

	class bdMarketplaceBalance final : public bdTaskResult
	{
	public:
		uint8_t currency_id{};
		uint32_t value{};

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_byte(static_cast<char>(this->currency_id));
			buffer->write_uint32(this->value);
		}
	};

	class bdMarketplaceCouponBatch final : public bdTaskResult
	{
	public:
		uint32_t coupon_type{};
		uint64_t batch_id{};
		uint32_t claimed_count{};
		uint32_t pending_count{};

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_uint32(this->coupon_type);
			buffer->write_uint64(this->batch_id);
			buffer->write_uint32(this->claimed_count);
			buffer->write_uint32(this->pending_count);
		}
	};

	class bdMarketplaceCoupon final : public bdTaskResult
	{
	public:
		std::string coupon_id; // Char [25]
		bdUserAccountID owner;
		bool claimed{};
		uint32_t product_id{};
		uint32_t item_id{};
		uint32_t item_quantity{};
		std::string metadata; // Blob [64]

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_string(this->coupon_id);
			this->owner.serialize(buffer);
			buffer->write_bool(this->claimed);
			buffer->write_uint32(this->product_id);
			this->owner.serialize(buffer);
			buffer->write_uint32(this->item_id);
			buffer->write_uint32(this->item_quantity);
			buffer->write_byte(0);
			buffer->write_uint32(0);
			buffer->write_int32(0);
			buffer->write_blob(this->metadata);
		}
	};

	class bdMarketplaceProduct final : public bdTaskResult
	{
	public:
		uint32_t product_id{};
		uint32_t item_id{};

		void serialize(byte_buffer* buffer) override
		{
			buffer->write_uint32(this->product_id);
			buffer->write_blob(std::string{}); // Name [135]
			buffer->write_blob(std::string{}); // Description [240]
			buffer->write_blob(std::string{}); // Data [64]
			buffer->write_uint16(0);
			buffer->write_uint32(0); // Modification time
			buffer->write_uint32(1);
			buffer->write_uint32(this->item_id);
			buffer->write_uint32(1);
			buffer->write_uint32(0); // Entitlements
		}
	};

	class bdMarketplaceItem final : public bdTaskResult
	{
	public:
		std::optional<bdUserAccountID> owner; // Left out where the message already names the player
		uint32_t item_id{};
		uint32_t quantity{};
		uint32_t mod_date_time{};
		std::string data; // Blob [64]

		void serialize(byte_buffer* buffer) override
		{
			if (this->owner)
			{
				this->owner->serialize(buffer);
			}

			buffer->write_uint32(this->item_id);
			buffer->write_uint32(this->quantity);
			buffer->write_uint32(0);
			buffer->write_blob(this->data);
			buffer->write_uint32(0xFFFFFFFF); // Expire date
			buffer->write_int64(0x7FFFFFFFFFFFFFFF); // Expire duration
			buffer->write_uint16(0); // Collision field
			buffer->write_uint32(this->mod_date_time);
		}
	};
}
