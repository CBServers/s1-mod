#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "fastfiles.hpp"

#include <utils/hook.hpp>

// Servers send only an index into these lists and animation tables, and the 2026 files moved entries in them
namespace network_lists
{
	namespace
	{
		struct list_change
		{
			std::string_view name;
			unsigned int count;
			unsigned int original_count;
			std::vector<std::string_view> removed;
			std::vector<std::pair<size_t, std::vector<const char*>>> added;
		};

		// ??? stands for the language, maps share the name "level", renamed effects have their new name
		const std::vector<list_change> changes =
		{
			{
				"ncs_mat_common_core_mp", 122, 123,
				{}, {{32, {"scoreboard_dog_tag"}}}
			},
			{
				"ncs_mat_common_mp", 254, 259,
				{}, {{145, {"rank_prestige11", "rank_prestige12", "rank_prestige13", "rank_prestige14", "rank_prestige15"}}}
			},
			{
				"ncs_mat_patch_common_mp", 23, 18,
				{"rank_prestige11", "rank_prestige12", "rank_prestige13", "rank_prestige14", "rank_prestige15"}
			},
			{
				"ncs_snd_common_mp", 3046, 3048,
				{"AT_anr0_dom_losta", "se_anr0_dom_losta"},
				{
					{2757, {"ui_practice_round_kill"}},
					{2878, {"wpn_combatknife_plr", "wpn_combatknife_stab_npc", "wpn_combatknife_stab_plr"}},
				}
			},
			{
				"ncs_snd_patch_common_mp", 21, 18,
				{"ui_practice_round_kill", "wpn_combatknife_plr", "wpn_combatknife_stab_npc", "wpn_combatknife_stab_plr"},
				{{15, {"se_anr0_dom_losta"}}}
			},
			{
				"ncs_snl_common_mp", 126, 127,
				{}, {{40, {"mus_practice_round_backing_track"}}}
			},
			{
				"ncs_snl_patch_common_mp", 1, 0,
				{"mus_practice_round_backing_track"}
			},
			{
				"ncs_mdl_level", 10, 10,
				{"npc_bomb_clown"}, {{7, {"projectile_tag"}}}
			},
			{
				"ncs_vfx_common_mp", 94, 93,
				{"vfx/explosion/emp_killstreak_mp"}
			},
			{
				"ncs_snd_common_zm_mp", 1533, 1535,
				{},
				{
					{562, {"mech_run_plr"}},
					{565, {"mech_walk_plr"}},
				}
			},
			{
				"ncs_wep_common_zm_mp", 5, 6,
				{}, {{2, {"iw5_sword_mp"}}}
			},
			{
				"ncs_mat_common_zombie_mp", 122, 123,
				{}, {{32, {"scoreboard_dog_tag"}}}
			},
			{
				"ncs_att_patch_common_zombie_mp", 11, 0,
				{"directhack", "foregrip", "opticsacog2", "opticseotech", "opticsreddot", "opticstargetenhancer",
					"opticsthermal", "parabolicmicrophone", "quickdraw", "stock", "variablereddot"}
			},
			{
				"ncs_mat_patch_common_zombie_mp", 5, 0,
				{"waypoint_esports_ctf_flag_neutral", "waypoint_esports_losing_blue", "waypoint_esports_losing_red",
					"waypoint_esports_taking_blue", "waypoint_esports_taking_red"}
			},
			{
				"ncs_loc_???_patch_common_zombie_mp", 49, 48,
				{"OBJECTIVES_SD_PRE_TEAM"}
			},
			{
				"ncs_snd_level", 2930, 2928,
				{"mech_run_plr", "mech_walk_plr"}
			},
			{
				"ncs_mdl_level", 320, 320,
				{"dlc_npc_microwave_gun_holo"}, {{0, {"dlc_npc_microwave_gun_holo"}}}
			},
			{
				"ncs_snd_level", 2974, 2972,
				{"mech_run_plr", "mech_walk_plr"}
			},
			{
				"ncs_vfx_level", 342, 350,
				{},
				{
					{71, {"vfx/gameplay/mp/zombie/dlc_pickup_zombies_01_dble_pts"}},
					{94, {"vfx/gameplay/mp/zombie/zombie_eye_armored", "vfx/gameplay/mp/zombie/zombie_eye_armored",
						"vfx/gameplay/mp/zombie/zombie_eye_armored", "vfx/gameplay/mp/zombie/zombie_eye_armored",
						"vfx/gameplay/mp/zombie/zombie_eye_armored", "vfx/gameplay/mp/zombie/zombie_eye_armored",
						"vfx/gameplay/mp/zombie/zombie_eye_armored"}},
				}
			},
			{
				"ncs_vfx_patch_mp_zombie_brg", 1, 0,
				{"vfx/gameplay/mp/zombie/dlc_pickup_zombies_01_dble_pts"}
			},
			{
				"ncs_snd_level", 3517, 3515,
				{"mech_run_plr", "mech_walk_plr"}
			},
			{
				"ncs_mat_level", 13, 10,
				{"screen_blood_directional_center_yellow", "screen_blood_directional_left_yellow",
					"screen_blood_directional_right_yellow"}
			},
			{
				"ncs_mdl_level", 251, 252,
				{}, {{21, {"dlc_weapon_box_01_noglass_static"}}}
			},
			{
				"ncs_snd_level", 2441, 2438,
				{"mech_run_plr", "mech_walk_plr", "zmb_intro_foley_pilot"}
			},
			{
				"ncs_vfx_level", 273, 274,
				{"vfx/gameplay/mp/zombie/zombie_torso_dismem_arm_le_chrz",
					"vfx/gameplay/mp/zombie/zombie_torso_dismem_arm_ri_chrz",
					"vfx/gameplay/mp/zombie/zombie_torso_dismem_leg_le_chrz",
					"vfx/gameplay/mp/zombie/zombie_torso_dismem_leg_ri_chrz"},
				{
					{57, {"vfx/gameplay/mp/zombie/dlc_pickup_zombies_01_dble_pts"}},
					{135, {"vfx/gameplay/mp/zombie/zombie_torso_dismem_arm_le_chrz"}},
					{138, {"vfx/gameplay/mp/zombie/zombie_torso_dismem_arm_ri_chrz"}},
					{144, {"vfx/gameplay/mp/zombie/zombie_torso_dismem_leg_le_chrz"}},
					{147, {"vfx/gameplay/mp/zombie/zombie_torso_dismem_leg_ri_chrz"}},
				}
			},
		};

		struct animation_change
		{
			std::string_view map;
			std::vector<std::string_view> added;
			bool single_jumps;
			bool zomboni_death;
		};

		// Animation states the 2026 files added to the zombies of the older maps
		const std::vector<animation_change> animation_changes =
		{
			{
				"mp_zombie_lab",
				{"start_sprint_v2", "stop_sprint_v2", "turn_run_quick", "turn_sprint_v2", "turn_sprint_v2_quick",
					"traverse_climbup_shaft", "spawn_railing", "spawn_low_vent", "alligator_trap_victim",
					"zomboni_trap_victim", "zomboni_attack_idle", "zomboni_attack_get_on", "zomboni_attack_leap_on",
					"zomboni_attack_player", "zomboni_attack_zomboni", "water_trap_victim", "sq_electrocute",
					"attack_sprint_v2"},
				true, false
			},
			{
				"mp_zombie_brg",
				{"traverse_climbup_shaft", "spawn_railing", "spawn_low_vent", "zomboni_trap_victim",
					"zomboni_attack_idle", "zomboni_attack_get_on", "zomboni_attack_leap_on", "zomboni_attack_player",
					"zomboni_attack_zomboni", "water_trap_victim", "sq_electrocute"},
				true, true
			},
			{
				"mp_zombie_ark",
				{"traverse_climbup_shaft", "spawn_railing", "spawn_low_vent", "sq_electrocute"},
				false, false
			},
		};

		std::unordered_map<std::string, std::vector<const char*>> original_lists;

		struct original_table
		{
			std::vector<game::AnimationState> states;
			uint64_t entry;
			unsigned int entry_index;
		};

		std::unordered_map<std::string, original_table> original_tables;

		bool is_list(const std::string_view& pattern, const std::string_view& name)
		{
			return std::ranges::equal(pattern, name, [](const char a, const char b)
			{
				return a == '?' || a == b;
			});
		}

		bool restore_list(const list_change& change, game::NetConstStrings* list)
		{
			if (list->entryCount != change.count || !is_list(change.name, list->name))
			{
				return false;
			}

			std::vector<const char*> strings(list->stringList, list->stringList + list->entryCount);
			const auto removed = std::erase_if(strings, [&](const std::string_view& string)
			{
				return std::ranges::find(change.removed, string) != change.removed.end();
			});

			if (removed != change.removed.size())
			{
				return false;
			}

			for (const auto& [index, names] : change.added)
			{
				if (index > strings.size())
				{
					return false;
				}

				strings.insert(strings.begin() + index, names.begin(), names.end());
			}

			if (strings.size() != change.original_count)
			{
				return false;
			}

			auto& original = original_lists[list->name];
			original = std::move(strings);
			list->stringList = original.data();
			list->entryCount = change.original_count;
			return true;
		}

		int register_list_stub(game::NetConstStrings* list)
		{
			for (const auto& change : changes)
			{
				if (restore_list(change, list))
				{
					break;
				}
			}

			return utils::hook::invoke<int>(0x140128B30, list);
		}

		void restore_states(const animation_change& change, const game::AnimationClass* anim_class)
		{
			auto* machine = anim_class->stateMachine;
			std::vector<game::AnimationState> states(machine->states, machine->states + machine->stateCount);

			// The new states stay available behind the original ones
			const auto added = std::ranges::stable_partition(states, [&](const game::AnimationState& state)
			{
				return std::ranges::find(change.added, game::SL_ConvertToString(state.name)) == change.added.end();
			});

			if (added.empty())
			{
				return;
			}

			auto& original = original_tables[anim_class->name];

			for (auto i = states.begin(); i != states.end(); ++i)
			{
				const std::string_view name = game::SL_ConvertToString(i->name);
				if (change.single_jumps && name.starts_with("traverse_jump_across_"))
				{
					i->entryCount = 1;
				}
				else if (change.zomboni_death && name == "death_full_body_run")
				{
					// This map lost the state that came next, a copy with its own animation entry stands in for it
					original.entry = *i->entries;
					i = states.insert(i + 1, *i);
					i->entryCount = 1;
					i->entries = &original.entry;
					i->entryIndices = &original.entry_index;
				}
			}

			original.states = std::move(states);
			machine->states = original.states.data();
			machine->stateCount = static_cast<unsigned short>(original.states.size());
		}

		void* link_anim_class_stub(const game::XAssetType type, game::XAssetHeader* header)
		{
			const auto fastfile = fastfiles::get_current_fastfile();
			const auto change = std::ranges::find(animation_changes, fastfile, &animation_change::map);
			if (change != animation_changes.end() && header->animClass->stateMachine)
			{
				restore_states(*change, header->animClass);
			}

			return utils::hook::invoke<void*>(0x1402708F0, type, header);
		}

		// The 2026 files lack this Zombies weapon, so the engine's default weapon keeps its index
		int is_default_weapon_stub(const game::XAssetType type, const char* name)
		{
			return name != "iw5_sword_mp"s && game::DB_IsXAssetDefault(type, name);
		}
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (game::environment::is_sp())
			{
				return;
			}

			utils::hook::call(0x140128283, register_list_stub);
			utils::hook::call(0x14016536A, is_default_weapon_stub);
			utils::hook::call(0x14027535A, link_anim_class_stub);
		}
	};
}

REGISTER_COMPONENT(network_lists::component)
