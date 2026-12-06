/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of DF3 Engine.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <https://www.gnu.org/licenses/>.
===========================================================================
*/

// ARC-85: Explicit level-state reset for the game/cgame shared library.
//
// Full symbol audit of jagamex86_64.so (815 mutable .data/.bss/UNIQUE symbols
// across 101 files) and jogamex86_64.so (690 across 92 files) breaks down as:
//
// 1. RESET IN Game_ResetLevelState() / Game_ResetCommonLevelState() /
//    CG_ResetLevelState() (called from InitGame before level parsing/spawning):
//    - Common game: bg_vehicleLoad (numVehicles, numVehicleWeapons,
//      g_vehicleInfo, g_vehWeaponInfo, parms - fixes FND-104 TAG_G_ALLOC UAF),
//      g_roff (roffs, num_roffs, g_bCollidableRoffs - TAG_G_ALLOC UAF),
//      g_itemLoad (itemNum, bg_itemlist), wp_saberLoad (saberParseKeywordHash,
//      hashSetup, Saber_SetColor, SaberParms), g_svcmds (s_exitViewDebounce),
//      g_mover (pushed_p), g_misc_model (temp_animFileIndex), g_objectives
//      (missionInfo_Updated), g_target (numNewICARUSEnts), g_ref (TAG_Init),
//      G_Timer (TIMER_Clear), q_shared (COM_ParseInit / com_token),
//      common/icarus (CSequencer / CTaskManager uniqueID counters).
//    - Common cgame: FxScheduler (gEffectsInPortal, gFxCurrentId,
//      g_vstrEffectsNeededPerSlot, gLoopedEffectArray), FxUtil (FX_Free,
//      activeFx, counters, fxInitialized), cg_consolecmds (s_writeCamNum),
//      cg_credits (CreditData, font/color), cg_drawtools (crosshair hDot),
//      cg_lights (cl_lightstyle, lastofs), cg_text (gfAdvanceHack,
//      giLinesOutput, giScrollTextPixelWidth), cg_effects (offX/offZ).
//    - Per-game game/cgame: g_main (killPlayerTimer, stop_icarus,
//      eventClearTime, player, g_char_seen / g_saber_color_seen,
//      navCalcPathTime), g_spawn (spawning, spawnVars, delayedShutDown,
//      G_ASPreCacheFree), g_active (cinematicHold*), g_combat
//      (g_lastClientDamaged), g_weapon (g_rocketLock*), wp_saber
//      (g_saberFlash*, g_saberNoEffects, g_noClashFlare, victim scratch),
//      bg_pmove (Flying, pm, c_pmove, waterForceJump, LastMatrixJumpTime),
//      bg_panimate (s_lastAnimWarningNum), g_client (s_whichAxes),
//      Q3_Interface (player_locked, cinematicSkipScript, textcolor_*),
//      Q3_Registers (JO Q3_InitVariables), NPC/NPC_reactions/NPC_spawn/
//      NPC_stats (JA modelsAlreadyDone, s_lastSaid)/NPC_utils,
//      AI_Jedi/AI_Stormtrooper/AI_Animal/AI_BobaFett (plus existing
//      Rail_Reset/Troop_Reset/Pilot_Reset), g_navigator/g_nav
//      (JA ClearAllNavStructures + mPathUsers/mSteerUsers; JO CheckedNodes,
//      fatalErrors, tempWaypointList, non-static marker), g_savegame
//      (strList), cg_camera (in_camera, client_camera), cg_draw (tempLock,
//      oldDif, sent*, zoom flip, FPS history, crosshair aim, rage/absorb/
//      protect timers, healthBarEnts), cg_ents (MatrixMode), cg_info
//      (obj_graphics), cg_main (NPCsPrecached, cg_skinHandlesAreLive,
//      gbUseTheseValuesFromLoadSave, iCGResetCount, qbVidRestartOccured,
//      NumMiscEnts, cg_numpermanents, fontsRegistered), cg_players (calcedMp,
//      saberOnSoundTime, said/said2, face/eye state, dummyGhoul2,
//      cg_animSoundsRead), cg_predict, cg_scoreboard, cg_view (zoomSoundTime,
//      wasForceSpeed, rangedFogging, camera state), cg_weapons
//      (speechDebounceTime).
//    - Existing InitGame/CG_PreInit resets: level, g_entities,
//      g_entityInUseBits, allocPoint (G_InitMemory), weaponData (WP_LoadWeaponParms),
//      cg, cgs, cg_entities, cg_weapons, cg_items, cg_localEntities,
//      cg_markPolys, cg_holdrand (CG_SeedRandom).
//
// 2. READ-ONLY / CONSTANT TABLES (placed in .data due to non-const C types):
//    - q_color.cpp colors, q_math.cpp axisDefault/vec2_zero/vec3_origin,
//      CVec3/4 axis constants, stringID_table_t, spawn_t, save_field_t,
//      field_t, saberMoveData, forcePower/hitLoc/damageModifier/weaponSpeed
//      tables, custom sound name tables, ItemParms, defaultStyles,
//      WP_MuzzlePoint, G_SetMovedir vectors, WHITE, NPCDEBUG_* colors,
//      parseMethods/flagNames/primitiveTypes FX parser tables.
//
// 3. INTENTIONALLY PROCESS-LIFETIME / RE-BOUND ON ENTRY:
//    - cvar_t* / vmCvar_t handles (188 JA / 134 JO, refreshed by G_InitCvars
//      and CG_RegisterCvars), CG_UIScale()::registered (cvar registration),
//      q_isOutcast (set by GetGameAPI), gi / globals / Q_syscall (set by
//      GetGameAPI / dllEntry), rufl hstring Pool()/FilePool() (interned
//      string/file handles), ratl::HandleSaltValue/OutputPrint,
//      libstdc++ STB_GNU_UNIQUE symbols (std::piecewise_construct,
//      std::__detail::__synth3way), holdrand (reseeded per map in DET-07).
//
// 4. PER-CALL SCRATCH BUFFERS (overwritten before read on every call):
//    - va(), vtos(), tv(), CG_Argv(), ConcatArgs(), Info_ValueForKey(),
//      Capitalize(), GetSubString(), UpperCaseFirstLettersOnly(),
//      SG_GetChidText(), AngleVectors(), G_ClearTrace(), AI_*Fire*(),
//      per-tick AI_* LOS/dist scratch, FX_Census_f(), CG_AddGhoul2Mark()
//      goreSkin, CG_SetEntitySoundPosition() v3Return, CG_FadeColor() color,
//      CG_PlaceString() str, CTaskManager::Get() tempBuffer,
//      Write/ReadGEntities iBlah/iDONE markers.

#include "sim/g_level_reset.h"
#include "sim/bg_thirdperson_orbit.h"

extern void COM_ParseInit( void );

// Common game resets
extern void BG_ResetAnimState( void );
extern void BG_ResetVehicleState( void );
extern void G_ResetRoffs( void );
extern void IT_ResetItemParms( void );
extern void WP_ResetSaberLoadState( void );
extern void G_ResetSvcmdsState( void );
extern void G_ResetMoverState( void );
extern void G_ResetMiscModelState( void );
extern void G_ResetObjectivesState( void );
extern void G_ResetTargetState( void );
extern void G_ResetWeaponState( void );
extern void G_ResetSpawnState( void );
extern void G_ResetSaveGameState( void );
extern void G_ResetClientState( void );
extern void TAG_Init( void );
extern void TIMER_Clear( void );

// Common ICARUS resets
extern void ICARUS_ResetSequencerUniqueID( void );
extern void ICARUS_ResetTaskManagerUniqueID( void );

// Common cgame resets
extern void FX_ResetSchedulerState( void );
extern void FX_ResetUtilState( void );
extern void CG_ResetConsoleCmdsState( void );
extern void CG_ResetCreditsState( void );
extern void CG_ResetDrawToolsState( void );
extern void CG_ResetLightStylesState( void );
extern void CG_ResetTextState( void );
extern void CG_ResetEffectsState( void );

void Game_ResetCommonLevelState( void )
{
	COM_ParseInit();

	BG_ResetAnimState();
	BG_ThirdPersonOrbit_Reset();
	BG_ResetVehicleState();
	G_ResetRoffs();
	IT_ResetItemParms();
	WP_ResetSaberLoadState();
	G_ResetSvcmdsState();
	G_ResetMoverState();
	G_ResetMiscModelState();
	G_ResetObjectivesState();
	G_ResetTargetState();
	G_ResetWeaponState();
	G_ResetSpawnState();
	G_ResetSaveGameState();
	G_ResetClientState();
	TAG_Init();
	TIMER_Clear();

	ICARUS_ResetSequencerUniqueID();
	ICARUS_ResetTaskManagerUniqueID();

	FX_ResetSchedulerState();
	FX_ResetUtilState();
	CG_ResetConsoleCmdsState();
	CG_ResetCreditsState();
	CG_ResetDrawToolsState();
	CG_ResetLightStylesState();
	CG_ResetTextState();
	CG_ResetEffectsState();
}
