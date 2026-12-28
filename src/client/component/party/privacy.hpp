#pragma once

#include <optional>
#include <string>

// Who may join the party we lead, and how many. Checked where joins arrive, see nat::may_join and native_party.cpp.
namespace party_privacy
{
	// Higher is stricter.
	enum class level : int
	{
		open = 0, // anyone who reaches us
		friends_only = 1, // whoever holds our token, which friends get by themselves
		invite_only = 2, // whoever holds our token, which only invites carry
		closed = 3,
	};

	const char* get_name(level value);

	// What the launcher calls it.
	const char* get_id(level value);
	std::optional<level> find_level(const std::string& id);

	// Our own setting, closed without parties. Any thread.
	level get_level();

	// There is a setting, which is not so without parties and before the saved one is read (main thread only).
	bool is_available();

	// The player's own choice, kept for the next start (main thread only).
	void set_level(level value);

	// Inviting from a closed party makes it invite only, until the game closes or the player changes it (main thread only).
	void open_for_invite();

	int count_players();

	// The party we lead has as many players as its leader allows.
	bool is_full();

	// For the menus.
	namespace menu
	{
		bool is_enabled();
		bool can_edit(); // members only see what the leader has chosen

		int get_level(); // -1 until the leader has told us
		int get_limit();
		int get_lowest_limit();
		int get_highest_limit();

		void set_level(int value);
		void set_limit(int value);
	}
}
