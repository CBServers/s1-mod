#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "component/command.hpp"
#include "component/console.hpp"
#include "component/ipc.hpp"
#include "component/nat.hpp"
#include "component/network.hpp"
#include "component/scheduler.hpp"
#include "component/toast.hpp"
#include "native.hpp"
#include "privacy.hpp"

#include <utils/string.hpp>

namespace party_privacy
{
	namespace
	{
		constexpr auto MIN_LIMIT = 2;
		constexpr auto NO_LIMIT = 18; // the engine's own limit in Multiplayer
		constexpr auto UNKNOWN = -1;
		constexpr auto MEMBER_WAITING = 4; // below that a player has asked, but is not in yet
		constexpr auto SEND_INTERVAL = 2s;

		game::dvar_t* saved_level{};
		game::dvar_t* saved_limit{};

		// The choice we last acted on, main thread only.
		int applied_level{UNKNOWN};

		// Read by the menus too.
		std::atomic<level> current_level{level::closed};
		std::atomic_int current_limit{NO_LIMIT};
		std::atomic_int leader_level{UNKNOWN};
		std::atomic_int leader_limit{UNKNOWN};

		bool is_member()
		{
			const auto* party = game::g_partyData.get();
			return party->inParty && !party->areWeHost;
		}

		// A member may still host their own match, where our own choice counts.
		bool follows_leader()
		{
			return is_member() && !nat::is_hosting_match();
		}

		int get_slots()
		{
			const auto* session = game::g_partyData->session;
			const auto slots = session ? session->dyn.privateSlots + session->dyn.publicSlots : 0;
			if (slots >= MIN_LIMIT)
			{
				return slots;
			}

			return game::Com_GetCurrentCoDPlayMode() == game::CODPLAYMODE_CORE ? NO_LIMIT : 4;
		}

		void change_level(const level value)
		{
			const auto before = current_level.exchange(value);
			if (before != value)
			{
				console::info("[party] privacy is now %s\n", get_name(value));
				ipc::flush_presence();
			}
		}

		void set_limit(const int value)
		{
			// The most this mode has room for means no limit, so it doesn't hold in the other mode.
			current_limit = value >= get_slots() ? NO_LIMIT : std::max(value, MIN_LIMIT);
			game::Dvar_SetInt(saved_limit, current_limit);
		}

		// The config is read after we register these, and a player may change them in the console.
		void follow_dvars()
		{
			if (saved_limit->current.integer != current_limit)
			{
				set_limit(saved_limit->current.integer);
			}

			if (std::exchange(applied_level, saved_level->current.integer) != saved_level->current.integer)
			{
				change_level(static_cast<level>(applied_level));
				nat::apply_party_privacy();
			}
		}

		// partyPrivacy payload: "<level> <limit>", so members see what the leader has chosen
		void send_to_members()
		{
			if (native_party::is_leading_party())
			{
				native_party::send_to_party("partyPrivacy", utils::string::va("%i %i", static_cast<int>(get_level()),
					std::min(current_limit.load(), get_slots())));
			}
			else if (!is_member())
			{
				leader_level = UNKNOWN;
				leader_limit = UNKNOWN;
			}
		}

		void handle_privacy(const game::netadr_s& from, const std::string& data)
		{
			if (!is_member() || !game::PartyClient_IsFromHost(game::g_partyData, &from))
			{
				return;
			}

			const auto fields = utils::string::split(data, ' ');
			if (fields.size() == 2)
			{
				const auto value = std::clamp(std::atoi(fields[0].data()), static_cast<int>(level::open), static_cast<int>(level::closed));
				if (leader_level.exchange(value) != value)
				{
					ipc::flush_presence();
				}
				leader_limit = std::clamp(std::atoi(fields[1].data()), MIN_LIMIT, NO_LIMIT);
			}
		}

		// "party_invite": without the launcher the leader hands the token over by hand
		void invite()
		{
			if (!native_party::is_leading_party() && !nat::is_hosting_match())
			{
				console::warn("[party] you lead no party\n");
				return;
			}

			open_for_invite();

			utils::string::set_clipboard_data("party_join " + nat::invite_token());
			console::info("[party] privacy %s, the party_join line for your friend is in the clipboard\n", get_name(get_level()));
		}
	}

	namespace menu
	{
		bool is_enabled()
		{
			return native_party::is_enabled();
		}

		bool can_edit()
		{
			return !follows_leader();
		}

		int get_level()
		{
			return follows_leader() ? leader_level.load() : static_cast<int>(current_level.load());
		}

		int get_limit()
		{
			return follows_leader() ? leader_limit.load() : std::min(current_limit.load(), get_slots());
		}

		int get_lowest_limit()
		{
			return std::clamp(count_players(), MIN_LIMIT, get_slots());
		}

		int get_highest_limit()
		{
			return get_slots();
		}

		void set_level(const int value)
		{
			scheduler::once([value]
			{
				if (can_edit() && value >= static_cast<int>(level::open) && value <= static_cast<int>(level::closed))
				{
					party_privacy::set_level(static_cast<level>(value));
				}
			}, scheduler::pipeline::main);
		}

		void set_limit(const int value)
		{
			scheduler::once([value]
			{
				if (can_edit())
				{
					party_privacy::set_limit(value);
				}
			}, scheduler::pipeline::main);
		}
	}

	const char* get_name(const level value)
	{
		switch (value)
		{
		case level::open:
			return "OPEN";
		case level::friends_only:
			return "FRIENDS ONLY";
		case level::invite_only:
			return "INVITE ONLY";
		default:
			return "CLOSED";
		}
	}

	const char* get_id(const level value)
	{
		switch (value)
		{
		case level::open:
			return "open";
		case level::friends_only:
			return "friends-only";
		case level::invite_only:
			return "invite-only";
		default:
			return "closed";
		}
	}

	std::optional<level> find_level(const std::string& id)
	{
		for (const auto value : {level::open, level::friends_only, level::invite_only, level::closed})
		{
			if (id == get_id(value))
			{
				return value;
			}
		}

		return {};
	}

	level get_level()
	{
		return current_level;
	}

	bool is_available()
	{
		return native_party::is_enabled() && saved_level && applied_level != UNKNOWN;
	}

	void set_level(const level value)
	{
		if (!native_party::is_enabled())
		{
			return;
		}

		applied_level = static_cast<int>(value);
		game::Dvar_SetInt(saved_level, applied_level);
		change_level(value);
		nat::apply_party_privacy();
	}

	void open_for_invite()
	{
		if (native_party::is_enabled() && get_level() == level::closed)
		{
			change_level(level::invite_only);
			toast::show("PARTY", "Your party is now invite only", "Players you invite can join");
		}

		nat::apply_party_privacy();
	}

	int count_players()
	{
		return static_cast<int>(std::ranges::count_if(game::g_partyData->partyMembers, [](const game::PartyMember& member)
		{
			return member.status >= MEMBER_WAITING;
		}));
	}

	bool is_full()
	{
		return count_players() >= std::min(current_limit.load(), get_slots());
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

			scheduler::once([]
			{
				saved_level = game::Dvar_RegisterInt("party_privacy", static_cast<int>(level::closed), static_cast<int>(level::open),
					static_cast<int>(level::closed), game::DVAR_FLAG_SAVED);
				saved_limit = game::Dvar_RegisterInt("party_limit", NO_LIMIT, MIN_LIMIT, NO_LIMIT, game::DVAR_FLAG_SAVED);

				scheduler::loop(follow_dvars, scheduler::pipeline::main, 250ms);
			}, scheduler::pipeline::main);

			network::on("partyPrivacy", handle_privacy);
			scheduler::loop(send_to_members, scheduler::pipeline::main, SEND_INTERVAL);

			command::add("party_invite", invite);
		}
	};
}

REGISTER_COMPONENT(party_privacy::component)
