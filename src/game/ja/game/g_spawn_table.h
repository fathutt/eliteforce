/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Jedi Academy per-game spawn table additions for src/game/common/game/g_spawn.cpp (ARC-03b).

#ifndef __G_SPAWN_TABLE_H__
#define __G_SPAWN_TABLE_H__

void SP_rail_mover( gentity_t *self );
void SP_rail_track( gentity_t *self );
void SP_rail_lane( gentity_t *self );
void SP_trigger_space( gentity_t *self );
void SP_trigger_shipboundary( gentity_t *self );
void SP_misc_model_static( gentity_t *self );
void SP_misc_weapon_shooter( gentity_t *self );
void SP_misc_weather_zone( gentity_t *self );
void SP_misc_bsp( gentity_t *self );
void SP_terrain( gentity_t *self );
void SP_misc_model_bomb_planted( gentity_t *self );
void SP_misc_model_beacon( gentity_t *self );
void SP_NPC_Player( gentity_t *self );
void SP_NPC_Rosh_Penin( gentity_t *self );
void SP_NPC_Tavion_New( gentity_t *self );
void SP_NPC_Alora( gentity_t *self );
void SP_NPC_Rax( gentity_t *self );
void SP_NPC_BobaFett( gentity_t *self );
void SP_NPC_Ragnos( gentity_t *self );
void SP_NPC_Lannik_Racto( gentity_t *self );
void SP_NPC_Kothos( gentity_t *self );
void SP_NPC_Chewbacca( gentity_t *self );
void SP_NPC_Merchant( gentity_t *self );
void SP_NPC_Human_Merc( gentity_t *self );
void SP_NPC_Snowtrooper( gentity_t *self );
void SP_NPC_RocketTrooper( gentity_t *self );
void SP_NPC_HazardTrooper( gentity_t *self );
void SP_NPC_Jawa( gentity_t *self );
void SP_NPC_Tusken( gentity_t *self );
void SP_NPC_Noghri( gentity_t *self );
void SP_NPC_Reborn_New( gentity_t *self );
void SP_NPC_Cultist( gentity_t *self );
void SP_NPC_Cultist_Saber( gentity_t *self );
void SP_NPC_Cultist_Saber_Powers( gentity_t *self );
void SP_NPC_Cultist_Destroyer( gentity_t *self );
void SP_NPC_Cultist_Commando( gentity_t *self );
void SP_NPC_Saboteur( gentity_t *self );
void SP_NPC_Monster_Rancor( gentity_t *self );
void SP_NPC_Monster_Mutant_Rancor( gentity_t *self );
void SP_NPC_Monster_Wampa( gentity_t *self );
void SP_NPC_Monster_Sand_Creature( gentity_t *self );
void SP_NPC_Droid_Assassin( gentity_t *self );
void SP_NPC_Droid_Saber( gentity_t *self );
void SP_CreateWind( gentity_t *self );
void SP_CreatePuffSystem( gentity_t *self );
void SP_CreateWindZone( gentity_t *self );
void SP_emplaced_eweb( gentity_t *self );

#define DF3_GAME_SPAWNS \
	{"rail_mover", SP_rail_mover}, \
	{"rail_track", SP_rail_track}, \
	{"rail_lane", SP_rail_lane}, \
	{"trigger_space", SP_trigger_space}, \
	{"trigger_shipboundary", SP_trigger_shipboundary}, \
	{"misc_model_static", SP_misc_model_static}, \
	{"misc_weapon_shooter", SP_misc_weapon_shooter}, \
	{"misc_weather_zone", SP_misc_weather_zone}, \
	{"misc_bsp", SP_misc_bsp}, \
	{"terrain", SP_terrain}, \
	{"misc_model_bomb_planted", SP_misc_model_bomb_planted}, \
	{"misc_model_beacon", SP_misc_model_beacon}, \
	{"NPC_Player", SP_NPC_Player}, \
	{"NPC_Rosh_Penin", SP_NPC_Rosh_Penin}, \
	{"NPC_Tavion_New", SP_NPC_Tavion_New}, \
	{"NPC_Alora", SP_NPC_Alora}, \
	{"NPC_Rax", SP_NPC_Rax}, \
	{"NPC_BobaFett", SP_NPC_BobaFett}, \
	{"NPC_Ragnos", SP_NPC_Ragnos}, \
	{"NPC_Lannik_Racto", SP_NPC_Lannik_Racto}, \
	{"NPC_Kothos", SP_NPC_Kothos}, \
	{"NPC_Chewbacca", SP_NPC_Chewbacca}, \
	{"NPC_Merchant", SP_NPC_Merchant}, \
	{"NPC_Human_Merc", SP_NPC_Human_Merc}, \
	{"NPC_Snowtrooper", SP_NPC_Snowtrooper}, \
	{"NPC_RocketTrooper", SP_NPC_RocketTrooper}, \
	{"NPC_HazardTrooper", SP_NPC_HazardTrooper}, \
	{"NPC_Jawa", SP_NPC_Jawa}, \
	{"NPC_Tusken", SP_NPC_Tusken}, \
	{"NPC_Noghri", SP_NPC_Noghri}, \
	{"NPC_Reborn_New", SP_NPC_Reborn_New}, \
	{"NPC_Cultist", SP_NPC_Cultist}, \
	{"NPC_Cultist_Saber", SP_NPC_Cultist_Saber}, \
	{"NPC_Cultist_Saber_Powers", SP_NPC_Cultist_Saber_Powers}, \
	{"NPC_Cultist_Destroyer", SP_NPC_Cultist_Destroyer}, \
	{"NPC_Cultist_Commando", SP_NPC_Cultist_Commando}, \
	{"NPC_Saboteur", SP_NPC_Saboteur}, \
	{"NPC_Monster_Rancor", SP_NPC_Monster_Rancor}, \
	{"NPC_Monster_Mutant_Rancor", SP_NPC_Monster_Mutant_Rancor}, \
	{"NPC_Monster_Wampa", SP_NPC_Monster_Wampa}, \
	{"NPC_Monster_Sand_Creature", SP_NPC_Monster_Sand_Creature}, \
	{"NPC_Droid_Assassin", SP_NPC_Droid_Assassin}, \
	{"NPC_Droid_Saber", SP_NPC_Droid_Saber}, \
	{"NPC_Colombian_Soldier", SP_NPC_Reborn}, \
	{"NPC_Colombian_Rebel", SP_NPC_Reborn}, \
	{"NPC_Colombian_EmplacedGunner", SP_NPC_ShadowTrooper}, \
	{"NPC_Manuel_Vergara_RMG", SP_NPC_Desann}, \
	{"fx_wind", SP_CreateWind}, \
	{"fx_puff", SP_CreatePuffSystem}, \
	{"fx_wind_zone", SP_CreateWindZone}, \
	{"emplaced_eweb", SP_emplaced_eweb},

#endif // __G_SPAWN_TABLE_H__
