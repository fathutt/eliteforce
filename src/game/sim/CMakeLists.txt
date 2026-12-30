# Hazard Engine -- 64-bit Single-Player simulation module (Season 1 + Season 2)

set(HZ_SIM_SOURCES
	"${GameDir}/sim/actor.cpp"
	"${GameDir}/sim/actor_acting.cpp"
	"${GameDir}/sim/actor_ai_nav.cpp"
	"${GameDir}/sim/actor_ai_queries.cpp"
	"${GameDir}/sim/actor_ai_states.cpp"
	"${GameDir}/sim/actor_archive.cpp"
	"${GameDir}/sim/actor_combat.cpp"
	"${GameDir}/sim/actor_combatsubsystem.cpp"
	"${GameDir}/sim/actor_conditionals.cpp"
	"${GameDir}/sim/actor_death.cpp"
	"${GameDir}/sim/actor_dialog.cpp"
	"${GameDir}/sim/actor_enemymanager.cpp"
	"${GameDir}/sim/actor_events.cpp"
	"${GameDir}/sim/actor_headwatcher.cpp"
	"${GameDir}/sim/actor_lipsync.cpp"
	"${GameDir}/sim/actor_locomotion.cpp"
	"${GameDir}/sim/actor_posturecontroller.cpp"
	"${GameDir}/sim/actor_sensoryperception.cpp"
	"${GameDir}/sim/actorgamecomponents.cpp"
	"${GameDir}/sim/actorstrategies.cpp"
	"${GameDir}/sim/actorutil.cpp"
	"${GameDir}/sim/ai_unified.cpp"
	"${GameDir}/sim/ammo.cpp"
	"${GameDir}/sim/animate.cpp"
	"${GameDir}/sim/archive.cpp"
	"${GameDir}/sim/armor.cpp"
	"${GameDir}/sim/beam.cpp"
	"${GameDir}/sim/behavior.cpp"
	"${GameDir}/sim/behavior_combat.cpp"
	"${GameDir}/sim/behavior_flight.cpp"
	"${GameDir}/sim/behavior_special.cpp"
	"${GameDir}/sim/behaviors_combat_assist.cpp"
	"${GameDir}/sim/behaviors_follow.cpp"
	"${GameDir}/sim/behaviors_idle_util.cpp"
	"${GameDir}/sim/behaviors_movement.cpp"
	"${GameDir}/sim/behaviors_specific.cpp"
	"${GameDir}/sim/body.cpp"
	"${GameDir}/sim/borg_adapt.cpp"
	"${GameDir}/sim/borg_alcove.cpp"
	"${GameDir}/sim/bspline.cpp"
	"${GameDir}/sim/camera.cpp"
	"${GameDir}/sim/camera_path.cpp"
	"${GameDir}/sim/cameramanager.cpp"
	"${GameDir}/sim/characterstate.cpp"
	"${GameDir}/sim/cinematic_armature.cpp"
	"${GameDir}/sim/cinematic_armature_events.cpp"
	"${GameDir}/sim/class.cpp"
	"${GameDir}/sim/cloak_system.cpp"
	"${GameDir}/sim/close_in_on_enemy.cpp"
	"${GameDir}/sim/close_in_on_player.cpp"
	"${GameDir}/sim/combat_hit_pipeline.cpp"
	"${GameDir}/sim/compiler.cpp"
	"${GameDir}/sim/corridor_combat_with_ranged_weapon.cpp"
	"${GameDir}/sim/cover_combat_with_ranged_weapon.cpp"
	"${GameDir}/sim/damage_modification.cpp"
	"${GameDir}/sim/debuglines.cpp"
	"${GameDir}/sim/decals.cpp"
	"${GameDir}/sim/dispenser.cpp"
	"${GameDir}/sim/dmg_cascade.cpp"
	"${GameDir}/sim/do_attack.cpp"
	"${GameDir}/sim/doors.cpp"
	"${GameDir}/sim/earthquake.cpp"
	"${GameDir}/sim/entity.cpp"
	"${GameDir}/sim/entity_combat.cpp"
	"${GameDir}/sim/entity_events.cpp"
	"${GameDir}/sim/entity_fx.cpp"
	"${GameDir}/sim/entity_script.cpp"
	"${GameDir}/sim/eps_grid.cpp"
	"${GameDir}/sim/equipment.cpp"
	"${GameDir}/sim/event.cpp"
	"${GameDir}/sim/explosion.cpp"
	"${GameDir}/sim/explosion_utils.cpp"
	"${GameDir}/sim/focus_interactable.cpp"
	"${GameDir}/sim/follow_path.cpp"
	"${GameDir}/sim/follow_path_to_entity.cpp"
	"${GameDir}/sim/follow_path_to_point.cpp"
	"${GameDir}/sim/game.cpp"
	"${GameDir}/sim/gamecmds.cpp"
	"${GameDir}/sim/gamecvars.cpp"
	"${GameDir}/sim/gameplaydatabase.cpp"
	"${GameDir}/sim/gameplayformulamanager.cpp"
	"${GameDir}/sim/gameplaymanager.cpp"
	"${GameDir}/sim/gamescript.cpp"
	"${GameDir}/sim/general_combat_with_melee_weapon.cpp"
	"${GameDir}/sim/general_combat_with_ranged_weapon.cpp"
	"${GameDir}/sim/gibs.cpp"
	"${GameDir}/sim/globalcmd.cpp"
	"${GameDir}/sim/globalcmd_world.cpp"
	"${GameDir}/sim/go_directly_to_point.cpp"
	"${GameDir}/sim/goo.cpp"
	"${GameDir}/sim/goto_current_helper_node.cpp"
	"${GameDir}/sim/goto_helper_node.cpp"
	"${GameDir}/sim/goto_helper_node_nearest_enemy.cpp"
	"${GameDir}/sim/gravpath.cpp"
	"${GameDir}/sim/groupcoordinator.cpp"
	"${GameDir}/sim/health.cpp"
	"${GameDir}/sim/helper_node.cpp"
	"${GameDir}/sim/helper_node_queries.cpp"
	"${GameDir}/sim/hold_position.cpp"
	"${GameDir}/sim/holodeck_sim.cpp"
	"${GameDir}/sim/hub_dialogue.cpp"
	"${GameDir}/sim/hub_schedule.cpp"
	"${GameDir}/sim/hull_breach.cpp"
	"${GameDir}/sim/hz_sim_bridge.cpp"
	"${GameDir}/sim/interpreter.cpp"
	"${GameDir}/sim/inventoryitem.cpp"
	"${GameDir}/sim/item.cpp"
	"${GameDir}/sim/level.cpp"
	"${GameDir}/sim/lexer.cpp"
	"${GameDir}/sim/light.cpp"
	"${GameDir}/sim/listener.cpp"
	"${GameDir}/sim/misc.cpp"
	"${GameDir}/sim/misc_entities.cpp"
	"${GameDir}/sim/move_random_direction.cpp"
	"${GameDir}/sim/mover.cpp"
	"${GameDir}/sim/nature.cpp"
	"${GameDir}/sim/navigate.cpp"
	"${GameDir}/sim/object.cpp"
	"${GameDir}/sim/path.cpp"
	"${GameDir}/sim/patrol.cpp"
	"${GameDir}/sim/phaser_modes.cpp"
	"${GameDir}/sim/play_anim.cpp"
	"${GameDir}/sim/player.cpp"
	"${GameDir}/sim/player_combat.cpp"
	"${GameDir}/sim/player_conditionals.cpp"
	"${GameDir}/sim/player_events.cpp"
	"${GameDir}/sim/player_interaction.cpp"
	"${GameDir}/sim/player_inventory.cpp"
	"${GameDir}/sim/player_move.cpp"
	"${GameDir}/sim/player_move_slopes.cpp"
	"${GameDir}/sim/player_movement.cpp"
	"${GameDir}/sim/player_start.cpp"
	"${GameDir}/sim/player_util.cpp"
	"${GameDir}/sim/player_view.cpp"
	"${GameDir}/sim/portal.cpp"
	"${GameDir}/sim/powerups.cpp"
	"${GameDir}/sim/program.cpp"
	"${GameDir}/sim/progression_system.cpp"
	"${GameDir}/sim/projectile.cpp"
	"${GameDir}/sim/puzzleobject.cpp"
	"${GameDir}/sim/rage_ai.cpp"
	"${GameDir}/sim/rotate_to_entity.cpp"
	"${GameDir}/sim/script.cpp"
	"${GameDir}/sim/scriptmaster.cpp"
	"${GameDir}/sim/scriptslave.cpp"
	"${GameDir}/sim/scriptslave_events.cpp"
	"${GameDir}/sim/scriptvariable.cpp"
	"${GameDir}/sim/select_best_weapon.cpp"
	"${GameDir}/sim/sentient.cpp"
	"${GameDir}/sim/sentient_damage.cpp"
	"${GameDir}/sim/sentient_weapons.cpp"
	"${GameDir}/sim/ship_deck_graph.cpp"
	"${GameDir}/sim/shrapnelbomb.cpp"
	"${GameDir}/sim/sim_legacy.cpp"
	"${GameDir}/sim/sim_main.cpp"
	"${GameDir}/sim/sim_math.cpp"
	"${GameDir}/sim/sim_phys.cpp"
	"${GameDir}/sim/sim_spawn.cpp"
	"${GameDir}/sim/sim_utils.cpp"
	"${GameDir}/sim/snipe_enemy.cpp"
	"${GameDir}/sim/soundman.cpp"
	"${GameDir}/sim/spawners.cpp"
	"${GameDir}/sim/specialfx.cpp"
	"${GameDir}/sim/squad_command.cpp"
	"${GameDir}/sim/stationary_fire_combat.cpp"
	"${GameDir}/sim/stationary_fire_combat_ex.cpp"
	"${GameDir}/sim/stationaryvehicle.cpp"
	"${GameDir}/sim/steering.cpp"
	"${GameDir}/sim/str.cpp"
	"${GameDir}/sim/talk.cpp"
	"${GameDir}/sim/teammateroster.cpp"
	"${GameDir}/sim/teleport_to_entity.cpp"
	"${GameDir}/sim/teleport_to_position.cpp"
	"${GameDir}/sim/torso_aim_and_fire_weapon.cpp"
	"${GameDir}/sim/transporter_enhancer.cpp"
	"${GameDir}/sim/trigger.cpp"
	"${GameDir}/sim/trigger_combat.cpp"
	"${GameDir}/sim/trigger_special.cpp"
	"${GameDir}/sim/use_alarm.cpp"
	"${GameDir}/sim/use_data.cpp"
	"${GameDir}/sim/vehicle.cpp"
	"${GameDir}/sim/watch_entity.cpp"
	"${GameDir}/sim/waypoints.cpp"
	"${GameDir}/sim/weapon.cpp"
	"${GameDir}/sim/weapon_dual_wield.cpp"
	"${GameDir}/sim/weapon_events.cpp"
	"${GameDir}/sim/weapon_fire.cpp"
	"${GameDir}/sim/weapon_overheat.cpp"
	"${GameDir}/sim/campaign_mechanics.cpp"
	"${GameDir}/sim/work.cpp"
	"${GameDir}/sim/worldspawn.cpp"
	"${GameDir}/sim/zerog_system.cpp"
	)

# GAME-02: object library linked directly into hazard / hazard.exe (no DLL boundary;
# OBJECT prevents static-archive stripping of CLASS_DECLARATION self-registrars on
# both Linux ld and MSVC, while core math/color/string/dfscript come from src/core/).
add_library(hazard_game OBJECT
	${HZ_SIM_SOURCES}
	)

set_target_properties(hazard_game PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	)

target_include_directories(hazard_game PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}"
	)

# Isolated server host library: keeps legacy sim headers strictly PRIVATE
# so hazard never gets conflicting legacy headers on its include path.
add_library(hazard_server_host STATIC
	"${CMAKE_SOURCE_DIR}/src/server/hz_world_col.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/hz_server.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/hz_asset_bridge.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/hz_fx_bridge.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/hz_anim_runtime.cpp"
	)
set_target_properties(hazard_server_host PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	)
target_include_directories(hazard_server_host PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}"
	)
target_link_libraries(hazard_server_host PUBLIC detour recast dffx hz_physics)
# Propagate OBJECT files directly to linked executables so static archive
# stripping never drops CLASS_DECLARATION self-registrars on ld or MSVC.
target_sources(hazard_server_host INTERFACE $<TARGET_OBJECTS:hazard_game>)
if(NOT MSVC)
	target_compile_options(hazard_server_host PRIVATE
		-Wall
		-Wextra
		-Wunused-parameter
		-Wmissing-field-initializers
		-Wcomment
		-Wwrite-strings
		$<$<COMPILE_LANGUAGE:CXX>:-Winvalid-offsetof>
		)
endif()

target_compile_definitions(hazard_game PRIVATE
	HAZARD_SIM_MODULE
	HAZARD_SINGLEPLAYER=1
	)

if(NOT MSVC)
	target_compile_definitions(hazard_game PRIVATE
		LINUX
		stricmp=strcasecmp
		strcmpi=strcasecmp
		strnicmp=strncasecmp
		_stricmp=strcasecmp
		_strnicmp=strncasecmp
		)
	target_compile_options(hazard_game PRIVATE
		-Wall
		-Wextra
		-Wunused-parameter
		-Wmissing-field-initializers
		-Wcomment
		-Wwrite-strings
		$<$<COMPILE_LANGUAGE:CXX>:-Winvalid-offsetof>
		)
else()
	target_compile_definitions(hazard_game PRIVATE
		MSVC_BUILD
		_CRT_SECURE_NO_WARNINGS
		_CRT_NONSTDC_NO_DEPRECATE
		NOMINMAX
		)
	target_compile_options(hazard_game PRIVATE
		/W3
		)
endif()
