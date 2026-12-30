#include <std_include.hpp>
#include "../services.hpp"
#include "../loot/drops.hpp"

namespace demonware
{
	bdReward::bdReward() : service(139, "bdReward")
	{
		this->register_task(1, &bdReward::report_play_time);
		this->register_task(2, &bdReward::claim_drop_tokens);
		this->register_task(3, &bdReward::report_challenges);
	}

	void bdReward::report_play_time(service_server* server, byte_buffer* /*buffer*/) const
	{
		// The supply_drops component counts the time itself, since not every server starts the game's own count
		server->create_reply(this->task_id())->send();
	}

	void bdReward::claim_drop_tokens(service_server* server, byte_buffer* /*buffer*/) const
	{
		// Tokens become drops as soon as they are earned, so none are left to claim
		server->create_reply(this->task_id())->send();
	}

	void bdReward::report_challenges(service_server* server, byte_buffer* buffer) const
	{
		std::string title;
		uint16_t count{};
		buffer->read_string(&title);
		buffer->read_uint16(&count);

		std::vector<uint32_t> challenges{};
		for (uint16_t i = 0; i < count; ++i)
		{
			uint64_t user_id{};
			std::string user_type;
			uint64_t challenge{};
			if (!buffer->read_uint64(&user_id) || !buffer->read_string(&user_type) || !buffer->read_uint64(&challenge))
			{
				break;
			}

			challenges.push_back(static_cast<uint32_t>(challenge));
		}

		server->create_reply(this->task_id())->send();

		loot::give_challenge_rewards(std::move(challenges));
	}
}
