#include <std_include.hpp>
#include "task_log.hpp"

#include <utils/flags.hpp>
#include <utils/io.hpp>
#include <utils/string.hpp>

namespace demonware
{
	namespace
	{
		constexpr size_t max_dump = 8192;

		bool is_enabled()
		{
			static const auto enabled = utils::flags::has_flag("dwlog");
			return enabled;
		}
	}

	void log_task(const uint8_t service_id, const std::string& data)
	{
		if (!is_enabled() || data.size() < 2)
		{
			return;
		}

		const auto body = data.substr(2);
		auto line = utils::string::va("%llu task service=%u task=%u size=%zu ", GetTickCount64(), service_id, static_cast<uint8_t>(data[1]), body.size())
			+ utils::string::dump_hex(body.substr(0, max_dump), "");
		line.push_back('\n');
		utils::io::write_file("logs/dw_tasks.log", line, true);
	}
}
