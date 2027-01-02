#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "command.hpp"
#include "console.hpp"
#include "dvars.hpp"
#include "network.hpp"
#include "party.hpp"
#include "party/route.hpp"

#include <utils/hook.hpp>
#include <utils/string.hpp>

namespace network
{
	namespace
	{
		std::unordered_map<std::string, callback>& get_callbacks()
		{
			static std::unordered_map<std::string, callback> callbacks{};
			return callbacks;
		}

		bool handle_command(game::netadr_s* address, const char* command, game::msg_t* message)
		{
			const auto cmd_string = utils::string::to_lower(command);
			auto& callbacks = get_callbacks();
			const auto handler = callbacks.find(cmd_string);
			const auto offset = cmd_string.size() + 5;
			if (message->cursize < offset || handler == callbacks.end())
			{
				return false;
			}

			const std::string data(message->data + offset, message->cursize - offset);

			handler->second(*address, data);
			return true;
		}

		void handle_command_stub(utils::hook::assembler& a)
		{
			const auto return_unhandled = a.newLabel();

			a.pushad64();

			a.mov(r8, rsi); // message
			a.mov(rdx, rdi); // command
			a.mov(rcx, r14); // netaddr

			a.call_aligned(handle_command);

			a.test(al, al);
			a.jz(return_unhandled);

			// Command handled
			a.popad64();
			a.mov(al, 1);
			a.jmp(0x14020AA10);

			a.bind(return_unhandled);
			a.popad64();
			a.jmp(0x14020A19A);
		}

		int net_compare_base_address(const game::netadr_s* a1, const game::netadr_s* a2)
		{
			if (a1->type == a2->type)
			{
				switch (a1->type)
				{
				case game::netadrtype_t::NA_BOT:
				case game::netadrtype_t::NA_LOOPBACK:
					return a1->port == a2->port;

				case game::netadrtype_t::NA_IP:
					return !memcmp(a1->ip, a2->ip, 4);
				case game::netadrtype_t::NA_BROADCAST:
					return true;
				default:
					break;
				}
			}

			return false;
		}

		// The engine knows a party peer by number; the ip and port beside it can be missing or a default.
		bool resolve_peer(game::netadr_s& address)
		{
			if (address.type != game::NA_IP || !party_route::is_route_handle(address.addrHandleIndex))
			{
				return true;
			}

			return party_route::resolve(address) || address.addr;
		}

		int net_compare_address(const game::netadr_s* a1, const game::netadr_s* a2)
		{
			auto first = *a1;
			auto second = *a2;
			const auto first_known = resolve_peer(first);
			const auto second_known = resolve_peer(second);
			if (!first_known || !second_known)
			{
				return first.type == second.type && first.addrHandleIndex == second.addrHandleIndex;
			}

			return net_compare_base_address(&first, &second) && first.port == second.port;
		}

		void reconnect_migrated_client(void*, game::netadr_s* from, const int, const int, const char*, const char*, bool)
		{
			// This happens when a client tries to rejoin after being recently disconnected, OR by a duplicated guid
			// We don't want this to do anything. It decides to crash seemingly randomly
			// Rather than try and let the player in, just tell them they are a duplicate player and reject connection
			game::NET_OutOfBandPrint(game::NS_SERVER, from, "error\nYou are already connected to the server.");
		}

		void* memmove_stub(void* dest, const void* src, std::size_t count)
		{
			return std::memmove(dest, src, std::min<std::size_t>(count, 1262));
		}
	}

	void on(const std::string& command, const callback& callback)
	{
		get_callbacks()[utils::string::to_lower(command)] = callback;
	}

	int dw_send_to_stub(const int size, const char* src, game::netadr_s* a3)
	{
		auto address = *a3;
		if (!resolve_peer(address))
		{
			return true;
		}

		sockaddr s = {};
		game::NetadrToSockadr(&address, &s);
		return sendto(*game::query_socket, src, size, 0, &s, 16) >= 0;
	}

	void send(const game::netadr_s& address, const std::string& command, const std::string& data, const char separator)
	{
		std::string packet = "\xFF\xFF\xFF\xFF";
		packet.append(command);
		packet.push_back(separator);
		packet.append(data);

		send_data(address, packet);
	}

	void send_data(const game::netadr_s& address, const std::string& data)
	{
		auto size = static_cast<int>(data.size());
		if (address.type == game::NA_LOOPBACK)
		{
			// TODO: Fix this for loopback
			if (size > 1280)
			{
				console::error("Packet was too long. Truncated!\n");
				size = 1280;
			}

			game::NET_SendLoopPacket(game::NS_CLIENT1, size, data.data(), &address);
		}
		else
		{
			game::Sys_SendPacket(size, data.data(), &address);
		}
	}

	bool are_addresses_equal(const game::netadr_s& a, const game::netadr_s& b)
	{
		return net_compare_address(&a, &b);
	}

	const char* net_adr_to_string(const game::netadr_s& a)
	{
		if (a.type == game::netadrtype_t::NA_LOOPBACK)
		{
			return "loopback";
		}

		if (a.type == game::netadrtype_t::NA_BOT)
		{
			return "bot";
		}

		if (a.type == game::netadrtype_t::NA_IP || a.type == game::netadrtype_t::NA_BROADCAST)
		{
			if (a.port)
			{
				return utils::string::va("%u.%u.%u.%u:%u", a.ip[0], a.ip[1], a.ip[2], a.ip[3], ::htons(a.port));
			}

			return utils::string::va("%u.%u.%u.%u", a.ip[0], a.ip[1], a.ip[2], a.ip[3]);
		}

		return "bad";
	}

	game::netadr_s address_from_string(const std::string& address)
	{
		game::netadr_s addr{};
		if (!game::NET_StringToAdr(address.data(), &addr))
		{
			addr.type = game::NA_BAD;
		}

		return addr;
	}

	std::string address_to_string(const game::netadr_s& address)
	{
		return net_adr_to_string(address);
	}

	std::string address_for_log(const std::string& address)
	{
		const auto dot = address.find('.');
		if (dot == std::string::npos || game::environment::is_dedi())
		{
			return address;
		}

		const auto port = address.find(':');
		return address.substr(0, dot) + "..." + (port == std::string::npos ? "" : address.substr(port));
	}

	std::string address_for_log(const game::netadr_s& address)
	{
		return address_for_log(address_to_string(address));
	}

	std::string resolve_ipv4(const std::string& host)
	{
		addrinfo hints{};
		hints.ai_family = AF_INET;
		hints.ai_socktype = SOCK_DGRAM;

		addrinfo* result = nullptr;
		if (getaddrinfo(host.data(), nullptr, &hints, &result) != 0 || !result)
		{
			return {};
		}

		char buffer[INET_ADDRSTRLEN]{};
		inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(result->ai_addr)->sin_addr, buffer, sizeof(buffer));
		freeaddrinfo(result);
		return buffer;
	}

	bool is_ip_address(const game::netadr_s& address)
	{
		return address.type == game::NA_IP;
	}

	bool is_private_ip(const game::netadr_s& address)
	{
		return address.ip[0] == 10
			|| (address.ip[0] == 100 && address.ip[1] >= 64 && address.ip[1] <= 127)
			|| (address.ip[0] == 172 && address.ip[1] >= 16 && address.ip[1] <= 31)
			|| (address.ip[0] == 192 && address.ip[1] == 168)
			|| (address.ip[0] == 169 && address.ip[1] == 254);
	}

	bool is_valid_public_ip(const game::netadr_s& address)
	{
		return is_ip_address(address)
			&& address.ip[0] != 0
			&& address.ip[0] != 127
			&& address.ip[0] < 224
			&& !is_private_ip(address);
	}

	// Like is_valid_public_ip but allows private/VPN ranges (join targets, candidates).
	bool is_connectable_address(const game::netadr_s& address)
	{
		return is_ip_address(address)
			&& address.ip[0] != 0
			&& address.ip[0] != 127
			&& address.ip[0] < 224
			&& ::ntohs(address.port) >= 1024;
	}

	uint16_t get_bound_port()
	{
		// The engine binds the socket itself, so ask the socket rather than tracking the bind.
		if (!game::environment::is_mp())
		{
			return 0;
		}

		const auto sock = *game::query_socket;
		if (sock == 0 || sock == INVALID_SOCKET)
		{
			return 0;
		}

		sockaddr_in local{};
		int length = sizeof(local);
		if (getsockname(sock, reinterpret_cast<sockaddr*>(&local), &length) != 0)
		{
			return 0;
		}

		return ::ntohs(local.sin_port);
	}

	game::dvar_t* register_netport_stub(const char* dvarName, int value, int min, int max, unsigned int flags,
	                                    const char* description)
	{
		auto dvar = game::Dvar_RegisterInt("net_port", 27016, 0, 0xFFFFu, game::DVAR_FLAG_LATCHED);

		// read net_port from command line
		command::read_startup_variable("net_port");

		return dvar;
	}

	utils::hook::detour data_checksum_hook;

	// Servers refuse a client whose data tables differ from theirs, so the 2026 files report the original checksum
	int data_checksum_stub()
	{
		constexpr auto original_checksum = 501526676;
		constexpr auto steam_2026_checksum = -138949509;

		const auto checksum = data_checksum_hook.invoke<int>();
		return checksum == steam_2026_checksum ? original_checksum : checksum;
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			{
				if (game::environment::is_sp())
				{
					return;
				}

				// redirect dw_sendto to raw socket
				//utils::hook::jump(0x1404D850A, reinterpret_cast<void*>(0x1404D849A));
				utils::hook::call(0x1404D851F, dw_send_to_stub);
				utils::hook::jump(game::Sys_SendPacket, dw_send_to_stub);

				// intercept command handling
				utils::hook::jump(0x14020A175, utils::hook::assemble(handle_command_stub), true);

				// handle xuid without secure connection
				utils::hook::nop(0x14043FFF8, 6);

				utils::hook::jump(0x1403DA700, net_compare_address);
				utils::hook::jump(0x1403DA750, net_compare_address);

				// don't establish secure conenction
				utils::hook::set<uint8_t>(0x140232BBD, 0xEB);
				utils::hook::set<uint8_t>(0x140232C9A, 0xEB);
				utils::hook::set<uint8_t>(0x140232F8D, 0xEB);
				utils::hook::set<uint8_t>(0x14020862F, 0xEB);

				// ignore unregistered connection
				utils::hook::jump(0x140439EA9, reinterpret_cast<void*>(0x140439E28));
				utils::hook::set<uint8_t>(0x140439E9E, 0xEB);

				// disable xuid verification
				utils::hook::set<uint8_t>(0x140022319, 0xEB);
				utils::hook::set<uint8_t>(0x140022334, 0xEB);

				// disable xuid verification
				utils::hook::nop(0x14043CC4C, 2);
				utils::hook::set<uint8_t>(0x14043CCA8, 0xEB);

				// ignore configstring mismatch
				utils::hook::set<uint8_t>(0x140211610, 0xEB);

				if (!game::environment::is_dedi())
				{
					data_checksum_hook.create(0x14013C780, data_checksum_stub);
				}

				// ignore dw handle in SV_PacketEvent
				utils::hook::set<uint8_t>(0x140442F6D, 0xEB);
				utils::hook::call(0x140442F61, &net_compare_address);

				// ignore dw handle in SV_FindClientByAddress
				utils::hook::set<uint8_t>(0x14044256D, 0xEB);
				utils::hook::call(0x140442561, &net_compare_address);

				// ignore dw handle in SV_DirectConnect
				utils::hook::set<uint8_t>(0x140439BA8, 0xEB);
				utils::hook::set<uint16_t>(0x140439DA5, 0xE990); // six byte jump, so nop + jmp
				utils::hook::call(0x140439B9B, net_compare_address);
				utils::hook::call(0x140439D98, net_compare_address);

				// increase cl_maxpackets
				dvars::override::register_int("cl_maxpackets", 1000, 1, 1000, game::DVAR_FLAG_SAVED);

				// increase snaps
				dvars::override::register_int("sv_remote_client_snapshot_msec", 33, 33, 100, game::DVAR_FLAG_NONE);

				// ignore impure client
				utils::hook::jump(0x14043AC0D, reinterpret_cast<void*>(0x14043ACA3));

				// don't send checksum
				utils::hook::set<uint8_t>(0x1404D84C0, 0);
				utils::hook::set<uint8_t>(0x1404D8519, 0);

				// don't read checksum
				utils::hook::jump(0x1404D842B, 0x1404D8453);

				// don't try to reconnect client
				utils::hook::call(0x140439D4D, reconnect_migrated_client);

				// allow server owner to modify net_port before the socket bind
				utils::hook::call(0x1404D7A3D, register_netport_stub);
				utils::hook::call(0x1404D7E28, register_netport_stub);

				// increase allowed packet size
				const auto max_packet_size = 0x20000;
				utils::hook::set<int>(0x1403DADE6, max_packet_size);
				utils::hook::set<int>(0x1403DAE20, max_packet_size);
				utils::hook::set<int>(0x1403DAD14, max_packet_size);
				utils::hook::set<int>(0x1403DAD35, max_packet_size);

				// ignore built in "print" oob command for security reasons
				utils::hook::set<std::uint8_t>(0x14020A723, 0xEB);
				if (!game::environment::is_dedi())
				{
					// we need this on the client for RCon
					on("print", [](const game::netadr_s& address, const std::string& message)
					{
						if (address != party::get_target())
						{
							return;
						}

						console::info("%s", message.data());
					});
				}

				// patch buffer overflow
				utils::hook::call(0x1403DA8A4, memmove_stub); // NET_DeferPacketToClient
			}
		}
	};
}

REGISTER_COMPONENT(network::component)
