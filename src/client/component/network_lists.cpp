#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include <utils/hook.hpp>

// Servers send only an index into these lists, and the 2026 files moved entries in them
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

		const std::vector<std::string_view> collectibles =
		{
			"ALIEN_COLLECTIBLES_PICKUP_AK12", "ALIEN_COLLECTIBLES_PICKUP_AUTO_SENTRY",
			"ALIEN_COLLECTIBLES_PICKUP_BREN", "ALIEN_COLLECTIBLES_PICKUP_CBJMS",
			"ALIEN_COLLECTIBLES_PICKUP_FP6", "ALIEN_COLLECTIBLES_PICKUP_G28",
			"ALIEN_COLLECTIBLES_PICKUP_HONEYBADGER", "ALIEN_COLLECTIBLES_PICKUP_IMBEL",
			"ALIEN_COLLECTIBLES_PICKUP_KAC", "ALIEN_COLLECTIBLES_PICKUP_KRISS",
			"ALIEN_COLLECTIBLES_PICKUP_L115A3", "ALIEN_COLLECTIBLES_PICKUP_M27",
			"ALIEN_COLLECTIBLES_PICKUP_M9A1", "ALIEN_COLLECTIBLES_PICKUP_MAGNUM",
			"ALIEN_COLLECTIBLES_PICKUP_MAUL", "ALIEN_COLLECTIBLES_PICKUP_MICROTAR",
			"ALIEN_COLLECTIBLES_PICKUP_MK32", "ALIEN_COLLECTIBLES_PICKUP_MP443",
			"ALIEN_COLLECTIBLES_PICKUP_MTS255", "ALIEN_COLLECTIBLES_PICKUP_P226",
			"ALIEN_COLLECTIBLES_PICKUP_PANZERFAUST", "ALIEN_COLLECTIBLES_PICKUP_PP19",
			"ALIEN_COLLECTIBLES_PICKUP_PROPANE_TANK", "ALIEN_COLLECTIBLES_PICKUP_RGM",
			"ALIEN_COLLECTIBLES_PICKUP_SC2010", "ALIEN_COLLECTIBLES_PICKUP_VEPR",
			"ALIEN_COLLECTIBLES_PICKUP_VKS"
		};

		const std::vector<std::string_view> collectibles_plus = []
		{
			auto names = collectibles;
			names.emplace_back("ALIEN_COLLECTIBLES_PLUS");
			return names;
		}();

		// ??? stands for the language, maps share the name "level"
		const std::vector<list_change> changes =
		{
			{
				"ncs_snl_code_post_gfx_mp", 11, 7,
				{"music_mainmenu_extinct_dlc1", "music_mainmenu_extinct_dlc2", "music_mainmenu_extinct_dlc3",
					"music_mainmenu_extinct_dlc4"}
			},
			{
				"ncs_mnu_common_core_mp", 2, 24,
				{"dev_vision_exec"}, {{0, {"ac130timer", "blood_effect_center", "blood_effect_left", "blood_effect_right", "changeclass",
					"changeclass_marines", "changeclass_opfor", "class", "class_marines", "class_opfor",
					"dev_vision_exec", "dirt_effect_center", "dirt_effect_left", "dirt_effect_right", "endgameupdate",
					"killedby_card_display", "killedby_card_hide", "perk_display", "perk_hide", "remotetank_timer",
					"team_marinesopfor", "team_mt_options", "youkilled_card_display"}}}
			},
			{
				"ncs_lui_common_mp", 77, 68,
				{"craft_current_item", "hitdeadeyekill", "hitkill", "hitkillblast", "hitkilljugg",
					"killcam_agent_firstperson", "mlg_view_change", "oracle", "thermodebuff_kill"}
			},
			{
				"ncs_mnu_level", 2, 1,
				{"dev_vision_exec"}
			},
			{
				"ncs_rmb_level", 14, 3,
				{"damage_heavy", "defaultweapon_fire", "defaultweapon_melee", "heavygun_fire", "minigun_rumble",
					"pistol_fire", "silencer_fire", "smg_fire", "viewmodel_large", "viewmodel_medium",
					"viewmodel_small"}
			},
			{
				"ncs_snd_level", 1361, 1344,
				{"mus_alien_dlc2_beacon_intro", "mus_alien_dlc2_cross", "mus_alien_dlc2_kraken",
					"mus_alien_dlc2_kraken_death", "mus_alien_dlc2_kraken_reemerge", "mus_alien_dlc2_kraken_submerge",
					"mus_alien_dlc2_tentacle", "mus_alien_dlc3_ark_intro", "mus_alien_dlc3_ark_runout",
					"mus_alien_dlc3_descent_intro", "mus_alien_dlc3_win_screen", "mus_alien_dlc4_ancestor_fight",
					"mus_alien_dlc4_ancestor_gate", "mus_alien_dlc4_cross_scene", "mus_alien_dlc4_end",
					"mus_alien_dlc4_last_intro", "mus_alien_dlc4_menu"}
			},
			{
				"ncs_vfx_level", 100, 98,
				{"vfx/gameplay/alien/vfx_alien_chopper_escape_ring",
					"vfx/gameplay/alien/vfx_alien_kraken_water_drip"}
			},
			{
				"ncs_mdl_level", 114, 113,
				{"tag_origin"}
			},
			{
				"ncs_rmb_level", 14, 3,
				{"ac130_105mm_fire", "damage_heavy", "defaultweapon_melee", "heavygun_fire", "minigun_rumble",
					"pistol_fire", "silencer_fire", "smg_fire", "viewmodel_large", "viewmodel_medium",
					"viewmodel_small"}
			},
			{
				"ncs_snd_level", 2062, 2052,
				{"mus_alien_dlc3_ark_intro", "mus_alien_dlc3_ark_runout", "mus_alien_dlc3_descent_intro",
					"mus_alien_dlc3_win_screen", "mus_alien_dlc4_ancestor_fight", "mus_alien_dlc4_ancestor_gate",
					"mus_alien_dlc4_cross_scene", "mus_alien_dlc4_end", "mus_alien_dlc4_last_intro",
					"mus_alien_dlc4_menu"}
			},
			{
				"ncs_vfx_level", 153, 152,
				{"vfx/gameplay/alien/vfx_alien_chopper_escape_ring"}
			},
			{
				"ncs_rmb_level", 16, 3,
				{"ac130_105mm_fire", "ac130_40mm_fire", "damage_heavy", "defaultweapon_fire", "defaultweapon_melee",
					"heavygun_fire", "minigun_rumble", "pistol_fire", "silencer_fire", "smg_fire", "viewmodel_large",
					"viewmodel_medium", "viewmodel_small"}
			},
			{
				"ncs_snd_level", 2229, 2223,
				{"mus_alien_dlc4_ancestor_fight", "mus_alien_dlc4_ancestor_gate", "mus_alien_dlc4_cross_scene",
					"mus_alien_dlc4_end", "mus_alien_dlc4_last_intro", "mus_alien_dlc4_menu"}
			},
			{
				"ncs_vfx_level", 130, 129,
				{"vfx/gameplay/alien/vfx_alien_chopper_escape_ring"}
			},
			{
				"ncs_rmb_level", 15, 3,
				{"ac130_105mm_fire", "damage_heavy", "defaultweapon_fire", "defaultweapon_melee", "heavygun_fire",
					"minigun_rumble", "pistol_fire", "silencer_fire", "smg_fire", "viewmodel_large",
					"viewmodel_medium", "viewmodel_small"}
			},
			{
				"ncs_mat_level", 1, 0,
				{"icon_ks_level_hud"}
			},
			{
				"ncs_mdl_level", 18, 17,
				{"tag_origin"}
			},
			{
				"ncs_rmb_level", 6, 0,
				{"ac130_40mm_fire", "defaultweapon_melee", "heavygun_fire", "viewmodel_large", "viewmodel_medium",
					"viewmodel_small"}
			},
			{
				"ncs_mdl_level", 28, 27,
				{"tag_origin"}
			},
			{
				"ncs_rmb_level", 6, 0,
				{"damage_heavy", "defaultweapon_melee", "heavygun_fire", "shotgun_fire", "silencer_fire",
					"viewmodel_small"}
			},
			{
				"ncs_rmb_level", 6, 0,
				{"ac130_25mm_fire", "defaultweapon_melee", "heavygun_fire", "viewmodel_large", "viewmodel_medium",
					"viewmodel_small"}
			},
			{
				"ncs_mat_level", 6, 5,
				{"icon_ks_level_hud"}
			},
			{
				"ncs_rmb_level", 4, 0,
				{"ac130_40mm_fire", "viewmodel_large", "viewmodel_medium", "viewmodel_small"}
			},
			{
				"ncs_mat_level", 2, 1,
				{"icon_ks_level_hud"}
			},
			{
				"ncs_rmb_level", 1, 0,
				{"ac130_40mm_fire"}
			},
			{
				"ncs_rmb_level", 1, 0,
				{"defaultweapon_fire"}
			},
			{
				"ncs_mdl_level", 26, 24,
				{"prop_flag_neutral", "tag_origin"}
			},
			{
				"ncs_rmb_level", 5, 0,
				{"defaultweapon_melee", "heavygun_fire", "viewmodel_large", "viewmodel_medium", "viewmodel_small"}
			},
			{
				"ncs_snd_level", 1516, 1515,
				{"alien_miasma_alarm"}
			},
			{
				"ncs_snl_level", 16, 17,
				{}, {{0, {"alien_miasma_alarm"}}}
			},
			{
				"ncs_mat_level", 1, 0,
				{"ac130_overlay_grain"}
			},
			{
				"ncs_rmb_level", 3, 0,
				{"ac130_105mm_fire", "ac130_25mm_fire", "ac130_40mm_fire"}
			},
			{
				"ncs_rmb_level", 4, 0,
				{"defaultweapon_melee", "viewmodel_large", "viewmodel_medium", "viewmodel_small"}
			},
			{
				"ncs_rmb_level", 6, 0,
				{"ac130_40mm_fire", "defaultweapon_melee", "pistol_fire", "silencer_fire", "viewmodel_medium",
					"viewmodel_small"}
			},
			{
				"ncs_mdl_level", 63, 61,
				{"prop_flag_neutral", "tag_origin"}
			},
			{
				"ncs_vfx_level", 57, 57,
				{"vfx/gameplay/explosions/weap/rpg/vfx_exp_rpg_wood"}, {{0, {"vfx/gameplay/explosions/weap/rpg/vfx_exp_rpg_wood"}}}
			},
			{
				"ncs_rmb_level", 1, 0,
				{"defaultweapon_melee"}
			},
			{
				"ncs_rmb_level", 5, 0,
				{"defaultweapon_melee", "pistol_fire", "viewmodel_large", "viewmodel_medium", "viewmodel_small"}
			},
			{
				"ncs_mat_patch_common_mp", 5, 4,
				{"combathigh_overlay"}
			},
			{
				"ncs_loc_???_common_core_mp", 156, 221,
				{}, {{70, {"OBJECTIVES_BLITZ", "OBJECTIVES_BLITZ_ATTACKER", "OBJECTIVES_BLITZ_ATTACKER_SCORE",
					"OBJECTIVES_BLITZ_DEFENDER", "OBJECTIVES_BLITZ_DEFENDER_HINT", "OBJECTIVES_BLITZ_DEFENDER_SCORE",
					"OBJECTIVES_BLITZ_HINT", "OBJECTIVES_CONF", "OBJECTIVES_CONF_HINT", "OBJECTIVES_CONF_SCORE",
					"OBJECTIVES_DD_ATTACKER", "OBJECTIVES_DD_ATTACKER_HINT", "OBJECTIVES_DD_ATTACKER_SCORE",
					"OBJECTIVES_DD_DEFENDER", "OBJECTIVES_DD_DEFENDER_HINT", "OBJECTIVES_DD_DEFENDER_SCORE",
					"OBJECTIVES_DD_OVERTIME_HINT", "OBJECTIVES_DM", "OBJECTIVES_DM_HINT", "OBJECTIVES_DM_SCORE",
					"OBJECTIVES_DOM", "OBJECTIVES_DOM_HINT", "OBJECTIVES_DOM_SCORE", "OBJECTIVES_FLAG_AWAY",
					"OBJECTIVES_FLAG_HOME", "OBJECTIVES_FLAG_NAME", "OBJECTIVES_GRND", "OBJECTIVES_GRND_CONFIRM",
					"OBJECTIVES_GRND_HINT", "OBJECTIVES_GRND_SCORE", "OBJECTIVES_INFECT", "OBJECTIVES_INFECT_HINT",
					"OBJECTIVES_INFECT_SCORE", "OBJECTIVES_JUGG", "OBJECTIVES_JUGG_HINT", "OBJECTIVES_JUGG_SCORE",
					"OBJECTIVES_KOTH", "OBJECTIVES_KOTH_HINT", "OBJECTIVES_KOTH_SCORE", "OBJECTIVES_MUGGER",
					"OBJECTIVES_MUGGER_HINT", "OBJECTIVES_MUGGER_SCORE", "OBJECTIVES_OIC", "OBJECTIVES_OIC_HINT",
					"OBJECTIVES_OIC_SCORE", "OBJECTIVES_SAB", "OBJECTIVES_SAB_HINT", "OBJECTIVES_SAB_SCORE",
					"OBJECTIVES_SD_ATTACKER", "OBJECTIVES_SD_ATTACKER_HINT", "OBJECTIVES_SD_ATTACKER_SCORE",
					"OBJECTIVES_SD_DEFENDER", "OBJECTIVES_SD_DEFENDER_HINT", "OBJECTIVES_SD_DEFENDER_SCORE",
					"OBJECTIVES_TDEF", "OBJECTIVES_TDEF_ATTACKER_HINT", "OBJECTIVES_TDEF_DEFENDER_HINT",
					"OBJECTIVES_TDEF_HINT", "OBJECTIVES_TDEF_SCORE", "OBJECTIVES_TJUGG", "OBJECTIVES_TJUGG_HINT",
					"OBJECTIVES_TJUGG_SCORE", "OBJECTIVES_WAR", "OBJECTIVES_WAR_HINT", "OBJECTIVES_WAR_SCORE"}}}
			},
			{
				"ncs_hnt_???_mp_alien_last", 211, 184,
				collectibles
			},
			{
				"ncs_loc_???_mp_alien_last", 348, 320,
				collectibles_plus
			},
			{
				"ncs_hnt_???_patch_mp_alien_armory", 138, 111,
				collectibles
			},
			{
				"ncs_loc_???_patch_mp_alien_armory", 250, 223,
				collectibles
			},
			{
				"ncs_hnt_???_patch_mp_alien_beacon", 176, 149,
				collectibles
			},
			{
				"ncs_loc_???_patch_mp_alien_beacon", 315, 287,
				collectibles_plus
			},
			{
				"ncs_hnt_???_patch_mp_alien_dlc3", 173, 146,
				collectibles
			},
			{
				"ncs_loc_???_patch_mp_alien_dlc3", 325, 297,
				collectibles_plus
			},
		};

		std::unordered_map<std::string, std::vector<const char*>> original_lists;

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

			return utils::hook::invoke<int>(0x1402084E0, list);
		}

		void* link_anim_class_stub(const game::XAssetType type, game::XAssetHeader* header)
		{
			// The size of an alien's update depends on this count, and mp_alien_town now has 8 in these tables
			constexpr std::string_view tables[] =
			{
				"alien_spitter_animstate", "alien_drone_animstate", "alien_goon_animstate", "alien_minion_animstate"
			};

			const auto* machine = header->animClass->stateMachine;
			if (machine && std::ranges::find(tables, game::SL_ConvertToString(machine->name)) != std::end(tables))
			{
				for (auto& state : std::span(machine->states, machine->stateCount))
				{
					if (game::SL_ConvertToString(state.name) == "traverse_group_3"s)
					{
						state.entryCount = 4;
					}
				}
			}

			return utils::hook::invoke<void*>(0x1403208E0, type, header);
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

			utils::hook::call(0x140207C23, register_list_stub);
			utils::hook::call(0x140324B4A, link_anim_class_stub);
		}
	};
}

REGISTER_COMPONENT(network_lists::component)
