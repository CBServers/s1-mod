#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "native.hpp"
#include "route.hpp"

#include <utils/hook.hpp>

namespace party_route
{
	namespace
	{
		constexpr auto UNKNOWN_HANDLE = 0xFFFFFFFFu;
		constexpr auto FIRST_HANDLE = 0x10000u; // the engine's own numbers are far below
		constexpr auto MAX_ROUTES = 64;
		constexpr uint16_t PARTY_PORT = 27016; // what the engine gives a peer it only has a number for

		struct route
		{
			game::XNADDR address{};
			game::netadr_s endpoint{}; // no ip and port until the peer has introduced itself
			uint64_t last_used{};

			bool has_endpoint() const
			{
				return endpoint.addr && endpoint.port;
			}
		};

		std::mutex mutex;
		std::vector<route> routes;
		unsigned int next_handle = FIRST_HANDLE;
		uint64_t use_counter{};
		std::atomic_bool has_routes{false}; // keeps the packet paths off the mutex while there is no party

		utils::hook::detour xnaddr_to_netadr_hook;
		utils::hook::detour netadr_to_xnaddr_hook;
		utils::hook::detour get_connection_status_hook;
		utils::hook::detour refresh_netadr_hook;
		utils::hook::detour stop_handle_timer_hook;
		utils::hook::detour start_handle_timer_hook;

		route* find(const game::XNADDR& address)
		{
			const auto entry = std::ranges::find(routes, address, &route::address);
			return entry == routes.end() ? nullptr : &*entry;
		}

		route* find(const unsigned int handle)
		{
			const auto entry = std::ranges::find_if(routes, [handle](const route& candidate)
			{
				return candidate.endpoint.addrHandleIndex == handle;
			});
			return entry == routes.end() ? nullptr : &*entry;
		}

		route& get_or_create(const game::XNADDR& address)
		{
			if (auto* known = find(address))
			{
				known->last_used = ++use_counter;
				return *known;
			}

			if (routes.size() >= MAX_ROUTES)
			{
				// Peers we never had an endpoint for go first.
				routes.erase(std::ranges::min_element(routes, {}, [](const route& entry)
				{
					return std::make_pair(entry.has_endpoint(), entry.last_used);
				}));
			}

			auto& created = routes.emplace_back();
			created.address = address;
			created.endpoint.type = game::NA_IP;
			created.endpoint.addrHandleIndex = next_handle++;
			created.last_used = ++use_counter;
			has_routes = true;
			return created;
		}

		// The stubs return 64 bits, since the engine tests the whole register in places.
		uint64_t xnaddr_to_netadr_stub(game::netadr_s* address, const game::XNADDR* xnaddr, const game::XNKID* session_id)
		{
			if (!address || !xnaddr || *xnaddr == game::XNADDR{} || *xnaddr == get_own_address())
			{
				return xnaddr_to_netadr_hook.invoke<uint64_t>(address, xnaddr, session_id);
			}

			std::lock_guard<std::mutex> lock(mutex);
			const auto& entry = get_or_create(*xnaddr);

			*address = entry.endpoint;
			if (!entry.has_endpoint())
			{
				address->port = PARTY_PORT;
			}

			return true;
		}

		uint64_t netadr_to_xnaddr_stub(const game::netadr_s* address, void* data, const unsigned int size, void* session_id)
		{
			if (!address || !is_route_handle(address->addrHandleIndex))
			{
				return netadr_to_xnaddr_hook.invoke<uint64_t>(address, data, size, session_id);
			}

			std::lock_guard<std::mutex> lock(mutex);
			const auto* entry = find(address->addrHandleIndex);
			if (!entry || !data || size < sizeof(entry->address))
			{
				return false;
			}

			std::memcpy(data, &entry->address, sizeof(entry->address));
			return true;
		}

		int get_connection_status_stub(const int handle)
		{
			if (!is_route_handle(handle))
			{
				return get_connection_status_hook.invoke<int>(handle);
			}

			std::lock_guard<std::mutex> lock(mutex);
			return find(static_cast<unsigned int>(handle)) ? 1 : 2; // 0 waiting, 1 connected, 2 dead
		}

		uint64_t refresh_netadr_stub(game::netadr_s* address)
		{
			if (!address || address->type != game::NA_IP || !is_route_handle(address->addrHandleIndex))
			{
				return refresh_netadr_hook.invoke<uint64_t>(address);
			}

			address->addr = 0;
			return resolve(*address);
		}

		struct connection
		{
			void** vtable;
			volatile long references;
		};

		void delete_connection_stub(void*, int)
		{
		}

		// The reliable queue only asks whether there is a connection behind the number, then releases it.
		connection** get_connection_stub(connection** result, const game::netadr_s* address)
		{
			if (!address || !is_route_handle(address->addrHandleIndex))
			{
				game::dwGetConnection(result, address);
				return result;
			}

			static void* vtable[] = {delete_connection_stub};
			static connection object{vtable, 1};

			std::lock_guard<std::mutex> lock(mutex);
			*result = find(address->addrHandleIndex) ? &object : nullptr;
			if (*result)
			{
				InterlockedIncrement(&object.references);
			}

			return result;
		}

		// Players outside the party have no number at all.
		bool is_engine_handle(const unsigned int handle)
		{
			return handle != UNKNOWN_HANDLE && !is_route_handle(handle);
		}

		// The engine looks the number up without checking its range.
		const game::XNKID* get_connection_security_id_stub(const int handle)
		{
			static constexpr game::XNKID no_session{};
			return is_engine_handle(handle) ? game::dwGetConnectionSecurityID(handle) : &no_session;
		}

		// The engine writes a timer for every session member, also without checking the range.
		void stop_handle_timer_stub(const game::netadr_s* address)
		{
			if (is_engine_handle(address->addrHandleIndex))
			{
				stop_handle_timer_hook.invoke<void>(address);
			}
		}

		void start_handle_timer_stub(const game::netadr_s* address)
		{
			if (is_engine_handle(address->addrHandleIndex))
			{
				start_handle_timer_hook.invoke<void>(address);
			}
		}

		// The engine leaves whatever number was there before, which could be the one it uses for itself.
		void sockaddr_to_netadr_stub(const sockaddr* from, game::netadr_s* address)
		{
			game::SockadrToNetadr(from, address);
			address->addrHandleIndex = find_handle(*address);
		}
	}

	game::XNADDR get_own_address()
	{
		const auto* address = game::dwGetLocalCommonAddr();
		return address ? *address : game::XNADDR{};
	}

	void add(const game::XNADDR& address, const game::netadr_s& endpoint)
	{
		if (address == game::XNADDR{} || endpoint.type != game::NA_IP || !endpoint.addr || !endpoint.port)
		{
			return;
		}

		std::lock_guard<std::mutex> lock(mutex);

		for (auto& entry : routes)
		{
			if (entry.endpoint.addr == endpoint.addr && entry.endpoint.port == endpoint.port)
			{
				entry.endpoint.addr = 0;
				entry.endpoint.port = 0;
			}
		}

		auto& entry = get_or_create(address);
		entry.endpoint.addr = endpoint.addr;
		entry.endpoint.port = endpoint.port;
	}

	std::optional<game::netadr_s> find_endpoint(const game::XNADDR& address)
	{
		std::lock_guard<std::mutex> lock(mutex);
		const auto* entry = find(address);
		if (!entry || !entry->has_endpoint())
		{
			return {};
		}

		return entry->endpoint;
	}

	unsigned int find_handle(const game::netadr_s& endpoint)
	{
		if (!has_routes || endpoint.type != game::NA_IP)
		{
			return UNKNOWN_HANDLE;
		}

		std::lock_guard<std::mutex> lock(mutex);
		for (auto& entry : routes)
		{
			if (entry.has_endpoint() && entry.endpoint.addr == endpoint.addr && entry.endpoint.port == endpoint.port)
			{
				entry.last_used = ++use_counter;
				return entry.endpoint.addrHandleIndex;
			}
		}

		return UNKNOWN_HANDLE;
	}

	bool is_route_handle(const unsigned int handle)
	{
		return has_routes && handle >= FIRST_HANDLE && handle != UNKNOWN_HANDLE;
	}

	bool resolve(game::netadr_s& address)
	{
		std::lock_guard<std::mutex> lock(mutex);
		const auto* entry = find(address.addrHandleIndex);
		if (!entry || !entry->has_endpoint())
		{
			return false;
		}

		address.addr = entry->endpoint.addr;
		address.port = entry->endpoint.port;
		return true;
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (!native_party::is_enabled())
			{
				return;
			}

			xnaddr_to_netadr_hook.create(0x140508D30, xnaddr_to_netadr_stub);
			netadr_to_xnaddr_hook.create(0x140509B40, netadr_to_xnaddr_stub);
			get_connection_status_hook.create(0x140509130, get_connection_status_stub);
			refresh_netadr_hook.create(0x14050A720, refresh_netadr_stub);
			stop_handle_timer_hook.create(0x1405090E0, stop_handle_timer_stub);
			start_handle_timer_hook.create(0x14050A4E0, start_handle_timer_stub);

			// Only the reliable queue, the other callers (0x14002B332, 0x14002B9E0) read the real object.
			utils::hook::call(0x1404CB850, get_connection_stub);
			utils::hook::call(0x1404CB9D0, get_connection_stub);

			utils::hook::call(0x140222D8E, get_connection_security_id_stub);
			utils::hook::call(0x1404D83F7, sockaddr_to_netadr_stub);
		}
	};
}

REGISTER_COMPONENT(party_route::component)
