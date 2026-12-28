#pragma once

#include "game/game.hpp"

// Maps the address a party peer publishes to the ip:port we reach it at. The engine only keeps a number for the peer.
namespace party_route
{
	// Our own published address, all zero when there is none.
	game::XNADDR get_own_address();

	// Replaces what was known about this peer or this endpoint.
	void add(const game::XNADDR& address, const game::netadr_s& endpoint);
	std::optional<game::netadr_s> find_endpoint(const game::XNADDR& address);

	// The peer's number, or -1 for an endpoint nobody introduced.
	unsigned int find_handle(const game::netadr_s& endpoint);
	bool is_route_handle(unsigned int handle);

	// Fills in ip and port from the peer's number; false when no endpoint is known.
	bool resolve(game::netadr_s& address);
}
