#include <std_include.hpp>
#include "stun_server.hpp"

#include "../byte_buffer.hpp"

#include "component/party/native.hpp"
#include "steam/steam.hpp"

#include <utils/cryptography.hpp>

namespace demonware
{
	namespace
	{
		struct public_endpoint
		{
			uint32_t ip = 0x0100007f;
			uint16_t port = 3074;
		};

		// Players are told apart by their published address, so it has to differ between two PCs. Nobody ever sends to it.
		public_endpoint get_public_endpoint()
		{
			if (!native_party::is_enabled())
			{
				return {};
			}

			static const auto endpoint = []
			{
				const auto id = steam::SteamUser()->GetSteamID().bits;
				const auto hash = utils::cryptography::sha1::compute(reinterpret_cast<const uint8_t*>(&id), sizeof(id));

				public_endpoint result{};
				std::memcpy(&result.ip, hash.data(), sizeof(result.ip));
				std::memcpy(&result.port, hash.data() + sizeof(result.ip), sizeof(result.port));
				result.ip = (result.ip & 0xFFFFFF00) | 11; // 11.x.x.x, never a private or loopback address
				result.port |= 0x0400;
				return result;
			}();

			return endpoint;
		}
	}

	void stun_server::handle(const endpoint_data& endpoint, const std::string& packet)
	{
		uint8_t type, version, padding;

		byte_buffer buffer(packet);
		buffer.set_use_data_types(false);
		buffer.read_byte(&type);
		buffer.read_byte(&version);
		buffer.read_byte(&padding);

		switch (type)
		{
		case 30:
			this->ip_discovery(endpoint);
			break;
		case 20:
			this->nat_discovery(endpoint);
			break;
		default:
			break;
		}
	}

	void stun_server::ip_discovery(const endpoint_data& endpoint)
	{
		const auto [ip, port] = get_public_endpoint();

		byte_buffer buffer;
		buffer.set_use_data_types(false);
		buffer.write_byte(31); // type
		buffer.write_byte(2); // version
		buffer.write_byte(0); // version
		buffer.write_uint32(ip); // external ip
		buffer.write_uint16(port); // port

		this->send(endpoint, buffer.get_buffer());
	}

	void stun_server::nat_discovery(const endpoint_data& endpoint)
	{
		const auto [ip, port] = get_public_endpoint();

		byte_buffer buffer;
		buffer.set_use_data_types(false);
		buffer.write_byte(21); // type
		buffer.write_byte(2); // version
		buffer.write_byte(0); // version
		buffer.write_uint32(ip); // external ip
		buffer.write_uint16(port); // port
		buffer.write_uint32(this->get_address()); // server ip
		buffer.write_uint16(3074); // server port

		this->send(endpoint, buffer.get_buffer());
	}
}
