#pragma once

namespace demonware
{
	// Writes every Demonware request to logs/dw_tasks.log when the game runs with -dwlog
	void log_task(uint8_t service_id, const std::string& data);
}
