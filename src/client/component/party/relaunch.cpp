#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "component/console.hpp"
#include "component/ipc.hpp"
#include "component/nat.hpp"
#include "component/scheduler.hpp"
#include "component/toast.hpp"
#include "native.hpp"
#include "relaunch.hpp"

#include "game/ui_scripting/execution.hpp"

#include <utils/cryptography.hpp>
#include <utils/string.hpp>

namespace party_relaunch
{
	namespace
	{
		constexpr auto ACK_TIMEOUT = 3s;
		constexpr auto RESTART_TIMEOUT = 15s;

		struct play_mode_info
		{
			int play_mode;
			const char* key; // the name the launcher knows it by
			const char* name;
		};

		constexpr play_mode_info PLAY_MODES[] =
		{
			{game::CODPLAYMODE_CORE, "mp", "Multiplayer"},
			{game::CODPLAYMODE_ZOMBIES, "zm", "Exo Zombies"},
			{game::CODPLAYMODE_SURVIVAL, "sv", "Exo Survival"},
		};

		enum class step
		{
			idle,
			asking,
			waiting,
			timed_out, // a late yes from the launcher still closes the game
			restarting,
		};

		struct relaunch_request
		{
			step state = step::idle;
			std::string id{};
			game::netadr_s leader{};
			std::string token{}; // from an invite
			play_mode_info mode{};
			std::chrono::steady_clock::time_point deadline{};
		};

		// Main thread only.
		relaunch_request request{};

		void tell(const std::string& problem)
		{
			const auto advice = "Start "s + request.mode.name + " yourself to join it";
			console::warn("[party] %s. %s\n", problem.data(), advice.data());
			toast::show("PARTY", problem, advice);
		}

		// The launcher hands this on to the new game as it is.
		std::string describe_party()
		{
			const auto& leader = request.leader;
			const std::string endpoint = utils::string::va(R"("ip":"%u.%u.%u.%u","port":%u)", leader.ip[0], leader.ip[1],
				leader.ip[2], leader.ip[3], ntohs(leader.port));
			if (request.token.empty())
			{
				return R"("kind":"direct",)" + endpoint;
			}

			std::string host;
			auto port = 0;
			nat::get_rendezvous(host, port);
			return utils::string::va(R"("kind":"nat","token":"%s","rendezvous":{"host":"%s","port":%i},"fallback":{%s})",
				request.token.data(), host.data(), port, endpoint.data());
		}

		void handle_ack_internal(const std::string& id, const bool accepted, const std::string& reason)
		{
			if (request.id != id || request.state == step::idle || request.state == step::asking)
			{
				return;
			}

			if (accepted)
			{
				console::info("[party] the launcher restarts the game in %s\n", request.mode.name);
				request.state = step::restarting;
				request.deadline = std::chrono::steady_clock::now() + RESTART_TIMEOUT;
				native_party::leave_on_quit();
				return;
			}

			// "failed" takes back a yes: the game could not be closed.
			if (request.state == step::restarting)
			{
				native_party::start_own_party();
			}

			if (request.state != step::timed_out)
			{
				tell(reason == "busy" ? "The launcher is busy" : reason == "mode" ? "The launcher can't start that mode"
					: reason == "failed" ? "The launcher could not close the game" : "The launcher refused the restart");
			}

			request = {};
		}

		void check_deadline()
		{
			if ((request.state != step::waiting && request.state != step::restarting)
				|| std::chrono::steady_clock::now() < request.deadline)
			{
				return;
			}

			if (request.state == step::waiting)
			{
				request.state = step::timed_out;
				tell("The launcher did not answer");
				return;
			}

			tell("The launcher did not restart the game");
			native_party::start_own_party();
			request = {};
		}
	}

	bool ask(const game::netadr_s& leader, const int play_mode, const std::string& token)
	{
		const auto mode = std::ranges::find(PLAY_MODES, play_mode, &play_mode_info::play_mode);
		if (mode == std::end(PLAY_MODES))
		{
			return false;
		}

		request = {};
		request.leader = leader;
		request.token = token;
		request.mode = *mode;

		const auto problem = "The party is in "s + mode->name;
		if (!ipc::is_connected())
		{
			tell(problem);
			return true;
		}

		request.id = utils::cryptography::random::get_challenge();
		request.state = step::asking;

		console::info("[party] %s, asking whether to restart\n", problem.data());
		ui_scripting::notify("cb_party_relaunch",
			{{"id", request.id}, {"text", problem + ". Restart the game in that mode?"}});
		return true;
	}

	void answer(const std::string& id, const bool restart)
	{
		if (request.state != step::asking || request.id != id)
		{
			return;
		}

		if (!restart)
		{
			request = {};
			return;
		}

		if (!native_party::is_menu_ready() || native_party::is_joining())
		{
			tell("The game can't restart right now");
			request = {};
			return;
		}

		const std::string message = utils::string::va(R"({"type":"party-relaunch","id":"%s","mode":"%s","party":{%s}})",
			request.id.data(), request.mode.key, describe_party().data());

		if (!ipc::send_message(message))
		{
			tell("The launcher is not running");
			request = {};
			return;
		}

		request.state = step::waiting;
		request.deadline = std::chrono::steady_clock::now() + ACK_TIMEOUT;
	}

	void handle_ack(const std::string& id, const bool accepted, const std::string& reason)
	{
		scheduler::once([=]
		{
			handle_ack_internal(id, accepted, reason);
		}, scheduler::pipeline::main);
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (native_party::is_enabled())
			{
				scheduler::loop(check_deadline, scheduler::pipeline::main, 250ms);
			}
		}
	};
}

REGISTER_COMPONENT(party_relaunch::component)
