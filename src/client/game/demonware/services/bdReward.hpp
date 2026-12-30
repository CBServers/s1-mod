#pragma once

namespace demonware
{
	class bdReward final : public service
	{
	public:
		bdReward();

	private:
		void report_play_time(service_server* server, byte_buffer* buffer) const;
		void claim_drop_tokens(service_server* server, byte_buffer* buffer) const;
		void report_challenges(service_server* server, byte_buffer* buffer) const;
	};
}
