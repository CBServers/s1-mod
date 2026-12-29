#pragma once
#include <utils/info_string.hpp>

namespace server_list
{
	using master_callback = std::function<void(const game::netadr_s&)>;

	// Runs right away for masters already resolved, otherwise on the main pipeline once their lookup succeeds
	void for_each_master_server(const master_callback& callback);
	bool is_master_server(const game::netadr_s& address);

	void handle_info_response(const game::netadr_s& address, const utils::info_string& info);

	bool sl_key_event(int key, int down);
}
