/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AI-06: Declarative spawn table replacing 81 copy-pasted SP_NPC_* stubs in
// NPC_spawn.cpp and 85 rows in g_spawn.cpp (zero engine headers for unit tests).

#ifndef DF3_NPC_SPAWN_TABLE_H
#define DF3_NPC_SPAWN_TABLE_H

#include <stddef.h>
#include <string.h>

enum df3NpcSpawnSpecial_t
{
	DF3_NPCSPAWN_NONE = 0,
	DF3_NPCSPAWN_GALAK,
	DF3_NPCSPAWN_JEDI,
	DF3_NPCSPAWN_REBEL,
	DF3_NPCSPAWN_IMPWORKER,
	DF3_NPCSPAWN_HUMAN_MERC,
	DF3_NPCSPAWN_STORMTROOPER_OFFICER,
	DF3_NPCSPAWN_CULTIST,
};

struct df3NpcSpawnRule_t
{
	int					flagMask;		// required bits in spawnflags (0 = fallback)
	const char *const	*pool;			// non-null if random pool
	int					poolCount;		// > 1 => pick random entry from pool
	const char			*fixedType;		// non-null if single deterministic type
};

struct df3NpcSpawnEntry_t
{
	const char					*classname;
	bool						overrideExisting;	// true => overwrite self->NPC_type unconditionally
	df3NpcSpawnSpecial_t		special;
	const df3NpcSpawnRule_t		*rules;
	int							ruleCount;
};

struct df3NpcSpawnResult_t
{
	bool		matched;
	const char	*npcType;
	int			spawnflags;
	bool		precacheGalakMech;
};

// Random pools
static const char *const kNpcPool_JediRandom[] = {
	"jedi_hf1", "jedi_hf2", "jedi_hm1", "jedi_hm2",
	"jedi_kdm1", "jedi_kdm2", "jedi_rm1", "jedi_rm2",
	"jedi_tf1", "jedi_tf2", "jedi_zf1", "jedi_zf2"
};
static const char *const kNpcPool_JediDefault[]  = { "Jedi", "Jedi2" };
static const char *const kNpcPool_Elder[]        = { "elder", "elder2" };
static const char *const kNpcPool_Prisoner[]     = { "Prisoner", "Prisoner2" };
static const char *const kNpcPool_Stormtrooper[] = { "StormTrooper", "StormTrooper2" };
static const char *const kNpcPool_Ugnaught[]     = { "Ugnaught", "Ugnaught2" };
static const char *const kNpcPool_Gran[]         = { "gran", "gran2" };
static const char *const kNpcPool_Weequay[]      = { "Weequay", "Weequay2", "Weequay3", "Weequay4" };
static const char *const kNpcPool_BespinCop[]    = { "BespinCop", "BespinCop2" };
static const char *const kNpcPool_ShadowTrooper[]= { "ShadowTrooper", "ShadowTrooper2" };

// Rule arrays (evaluated in order; first matching flagMask wins, 0 = default)
#define DF3_FIXED_RULE( name, typeStr ) \
	static const df3NpcSpawnRule_t kRules_##name[] = { { 0, nullptr, 0, typeStr } }

DF3_FIXED_RULE( Player,                "Player" );
DF3_FIXED_RULE( Lando,                 "Lando" );
DF3_FIXED_RULE( Jan,                   "Jan" );
DF3_FIXED_RULE( Luke,                  "Luke" );
DF3_FIXED_RULE( MonMothma,             "MonMothma" );
DF3_FIXED_RULE( Tavion,                "Tavion" );
DF3_FIXED_RULE( Reelo,                 "Reelo" );
DF3_FIXED_RULE( Desann,                "Desann" );
DF3_FIXED_RULE( Rax,                   "Rax" );
DF3_FIXED_RULE( BobaFett,              "Boba_Fett" );
DF3_FIXED_RULE( Ragnos,                "Ragnos" );
DF3_FIXED_RULE( Lannik_Racto,          "lannik_racto" );
DF3_FIXED_RULE( Chewbacca,             "Chewie" );
DF3_FIXED_RULE( Bartender,             "Bartender" );
DF3_FIXED_RULE( MorganKatarn,          "MorganKatarn" );
DF3_FIXED_RULE( Merchant,              "merchant" );
DF3_FIXED_RULE( Snowtrooper,           "snowtrooper" );
DF3_FIXED_RULE( Tie_Pilot,             "stormpilot" );
DF3_FIXED_RULE( Trandoshan,            "Trandoshan" );
DF3_FIXED_RULE( Noghri,                "noghri" );
DF3_FIXED_RULE( Cultist_Commando,      "cultistcommando" );
DF3_FIXED_RULE( Cultist_Destroyer,     "cultist_destroyer" );
DF3_FIXED_RULE( Monster_Murjj,         "Murjj" );
DF3_FIXED_RULE( Monster_Swamp,         "Swamp" );
DF3_FIXED_RULE( Monster_Howler,        "howler" );
DF3_FIXED_RULE( Monster_Mutant_Rancor, "mutant_rancor" );
DF3_FIXED_RULE( Monster_Wampa,         "wampa" );
DF3_FIXED_RULE( MineMonster,           "minemonster" );
DF3_FIXED_RULE( Monster_Claw,          "Claw" );
DF3_FIXED_RULE( Monster_Glider,        "Glider" );
DF3_FIXED_RULE( Monster_Flier2,        "Flier2" );
DF3_FIXED_RULE( Monster_Lizard,        "Lizard" );
DF3_FIXED_RULE( Monster_Fish,          "Fish" );
DF3_FIXED_RULE( Droid_Interrogator,    "interrogator" );
DF3_FIXED_RULE( Droid_Probe,           "probe" );
DF3_FIXED_RULE( Droid_Mark1,           "mark1" );
DF3_FIXED_RULE( Droid_Mark2,           "mark2" );
DF3_FIXED_RULE( Droid_ATST,            "atst" );
DF3_FIXED_RULE( Droid_Remote,          "remote_sp" );
DF3_FIXED_RULE( Droid_Seeker,          "seeker" );
DF3_FIXED_RULE( Droid_Sentry,          "sentry" );
DF3_FIXED_RULE( Droid_Gonk,            "gonk" );
DF3_FIXED_RULE( Droid_Mouse,           "mouse" );
DF3_FIXED_RULE( Droid_Assassin,        "assassin_droid" );

#undef DF3_FIXED_RULE

static const df3NpcSpawnRule_t kRules_Kyle[] = {
	{ 1, nullptr, 0, "Kyle_boss" },
	{ 0, nullptr, 0, "Kyle" },
};
static const df3NpcSpawnRule_t kRules_Rosh_Penin[] = {
	{ 1, nullptr, 0, "rosh_dark" },
	{ 2, nullptr, 0, "rosh_penin_noforce" },
	{ 0, nullptr, 0, "rosh_penin" },
};
static const df3NpcSpawnRule_t kRules_Tavion_New[] = {
	{ 1, nullptr, 0, "tavion_scepter" },
	{ 2, nullptr, 0, "tavion_sith_sword" },
	{ 0, nullptr, 0, "tavion_new" },
};
static const df3NpcSpawnRule_t kRules_Alora[] = {
	{ 1, nullptr, 0, "alora_dual" },
	{ 0, nullptr, 0, "alora" },
};
static const df3NpcSpawnRule_t kRules_Kothos[] = {
	{ 1, nullptr, 0, "VKothos" },
	{ 0, nullptr, 0, "DKothos" },
};
static const df3NpcSpawnRule_t kRules_Prisoner[] = {
	{ 1, kNpcPool_Elder,    2, nullptr },
	{ 0, kNpcPool_Prisoner, 2, nullptr },
};
static const df3NpcSpawnRule_t kRules_Human_Merc[] = {
	{ 1, nullptr, 0, "human_merc_bow" },
	{ 2, nullptr, 0, "human_merc_rep" },
	{ 4, nullptr, 0, "human_merc_flc" },
	{ 8, nullptr, 0, "human_merc_cnc" },
	{ 0, nullptr, 0, "human_merc" },
};
static const df3NpcSpawnRule_t kRules_Stormtrooper[] = {
	{ 8, nullptr, 0, "rockettrooper" },
	{ 4, nullptr, 0, "stofficeralt" },
	{ 2, nullptr, 0, "stcommander" },
	{ 1, nullptr, 0, "stofficer" },
	{ 0, kNpcPool_Stormtrooper, 2, nullptr },
};
static const df3NpcSpawnRule_t kRules_RocketTrooper[] = {
	{ 1, nullptr, 0, "rockettrooper2Officer" },
	{ 0, nullptr, 0, "rockettrooper2" },
};
static const df3NpcSpawnRule_t kRules_HazardTrooper[] = {
	{ 1, nullptr, 0, "hazardtrooperofficer" },
	{ 2, nullptr, 0, "hazardtrooperconcussion" },
	{ 0, nullptr, 0, "hazardtrooper" },
};
static const df3NpcSpawnRule_t kRules_Ugnaught[] = {
	{ 0, kNpcPool_Ugnaught, 2, nullptr },
};
static const df3NpcSpawnRule_t kRules_Jawa[] = {
	{ 1, nullptr, 0, "jawa_armed" },
	{ 0, nullptr, 0, "jawa" },
};
static const df3NpcSpawnRule_t kRules_Gran[] = {
	{ 1, nullptr, 0, "granshooter" },
	{ 2, nullptr, 0, "granboxer" },
	{ 0, kNpcPool_Gran, 2, nullptr },
};
static const df3NpcSpawnRule_t kRules_Rodian[] = {
	{ 1, nullptr, 0, "rodian2" },
	{ 0, nullptr, 0, "rodian" },
};
static const df3NpcSpawnRule_t kRules_Weequay[] = {
	{ 0, kNpcPool_Weequay, 4, nullptr },
};
static const df3NpcSpawnRule_t kRules_Tusken[] = {
	{ 1, nullptr, 0, "tuskensniper" },
	{ 0, nullptr, 0, "tusken" },
};
static const df3NpcSpawnRule_t kRules_SwampTrooper[] = {
	{ 1, nullptr, 0, "SwampTrooper2" },
	{ 0, nullptr, 0, "SwampTrooper" },
};
static const df3NpcSpawnRule_t kRules_Imperial[] = {
	{ 1, nullptr, 0, "ImpOfficer" },
	{ 2, nullptr, 0, "ImpCommander" },
	{ 0, nullptr, 0, "Imperial" },
};
static const df3NpcSpawnRule_t kRules_BespinCop[] = {
	{ 0, kNpcPool_BespinCop, 2, nullptr },
};
static const df3NpcSpawnRule_t kRules_Reborn[] = {
	{ 1, nullptr, 0, "rebornforceuser" },
	{ 2, nullptr, 0, "rebornfencer" },
	{ 4, nullptr, 0, "rebornacrobat" },
	{ 8, nullptr, 0, "rebornboss" },
	{ 0, nullptr, 0, "reborn" },
};
static const df3NpcSpawnRule_t kRules_Reborn_New[] = {
	{ 8 | 1, nullptr, 0, "RebornMasterDual" },
	{ 8 | 2, nullptr, 0, "RebornMasterStaff" },
	{ 8,     nullptr, 0, "RebornMaster" },
	{ 4 | 1, nullptr, 0, "reborn_dual2" },
	{ 4 | 2, nullptr, 0, "reborn_staff2" },
	{ 4,     nullptr, 0, "reborn_new2" },
	{ 1,     nullptr, 0, "reborn_dual" },
	{ 2,     nullptr, 0, "reborn_staff" },
	{ 0,     nullptr, 0, "reborn_new" },
};
static const df3NpcSpawnRule_t kRules_Cultist_Saber[] = {
	{ 1 | 8, nullptr, 0, "cultist_saber_med_throw" },
	{ 1,     nullptr, 0, "cultist_saber_med" },
	{ 2 | 8, nullptr, 0, "cultist_saber_strong_throw" },
	{ 2,     nullptr, 0, "cultist_saber_strong" },
	{ 4 | 8, nullptr, 0, "cultist_saber_all_throw" },
	{ 4,     nullptr, 0, "cultist_saber_all" },
	{ 8,     nullptr, 0, "cultist_saber_throw" },
	{ 0,     nullptr, 0, "cultist_saber" },
};
static const df3NpcSpawnRule_t kRules_Cultist_Saber_Powers[] = {
	{ 1 | 8, nullptr, 0, "cultist_saber_med_throw2" },
	{ 1,     nullptr, 0, "cultist_saber_med2" },
	{ 2 | 8, nullptr, 0, "cultist_saber_strong_throw2" },
	{ 2,     nullptr, 0, "cultist_saber_strong2" },
	{ 4 | 8, nullptr, 0, "cultist_saber_all_throw2" },
	{ 4,     nullptr, 0, "cultist_saber_all2" },
	{ 8,     nullptr, 0, "cultist_saber_throw2" },
	{ 0,     nullptr, 0, "cultist_saber2" },
};
static const df3NpcSpawnRule_t kRules_ShadowTrooper[] = {
	{ 0, kNpcPool_ShadowTrooper, 2, nullptr },
};
static const df3NpcSpawnRule_t kRules_Saboteur[] = {
	{ 1, nullptr, 0, "saboteursniper" },
	{ 2, nullptr, 0, "saboteurpistol" },
	{ 4, nullptr, 0, "saboteurcommando" },
	{ 0, nullptr, 0, "saboteur" },
};
static const df3NpcSpawnRule_t kRules_Monster_Rancor[] = {
	{ 1, nullptr, 0, "mutant_rancor" },
	{ 0, nullptr, 0, "rancor" },
};
static const df3NpcSpawnRule_t kRules_Monster_Sand_Creature[] = {
	{ 1, nullptr, 0, "sand_creature_fast" },
	{ 0, nullptr, 0, "sand_creature" },
};
static const df3NpcSpawnRule_t kRules_Droid_R2D2[] = {
	{ 1, nullptr, 0, "r2d2_imp" },
	{ 0, nullptr, 0, "r2d2" },
};
static const df3NpcSpawnRule_t kRules_Droid_R5D2[] = {
	{ 1, nullptr, 0, "r5d2_imp" },
	{ 0, nullptr, 0, "r5d2" },
};
static const df3NpcSpawnRule_t kRules_Droid_Protocol[] = {
	{ 1, nullptr, 0, "protocol_imp" },
	{ 0, nullptr, 0, "protocol" },
};
static const df3NpcSpawnRule_t kRules_Droid_Saber[] = {
	{ 1, nullptr, 0, "saber_droid_training" },
	{ 0, nullptr, 0, "saber_droid" },
};

#define DF3_SPAWN_ROW( cls, ov, spec, arr ) \
	{ cls, ov, spec, arr, (int)( sizeof( arr ) / sizeof( ( arr )[0] ) ) }

static const df3NpcSpawnEntry_t kDf3NpcSpawnTable[] = {
	DF3_SPAWN_ROW( "NPC_Player",                true,  DF3_NPCSPAWN_NONE, kRules_Player ),
	DF3_SPAWN_ROW( "NPC_Kyle",                  true,  DF3_NPCSPAWN_NONE, kRules_Kyle ),
	DF3_SPAWN_ROW( "NPC_Lando",                 true,  DF3_NPCSPAWN_NONE, kRules_Lando ),
	DF3_SPAWN_ROW( "NPC_Jan",                   true,  DF3_NPCSPAWN_NONE, kRules_Jan ),
	DF3_SPAWN_ROW( "NPC_Luke",                  true,  DF3_NPCSPAWN_NONE, kRules_Luke ),
	DF3_SPAWN_ROW( "NPC_MonMothma",             true,  DF3_NPCSPAWN_NONE, kRules_MonMothma ),
	DF3_SPAWN_ROW( "NPC_Rosh_Penin",            true,  DF3_NPCSPAWN_NONE, kRules_Rosh_Penin ),
	DF3_SPAWN_ROW( "NPC_Tavion",                true,  DF3_NPCSPAWN_NONE, kRules_Tavion ),
	DF3_SPAWN_ROW( "NPC_Tavion_New",            true,  DF3_NPCSPAWN_NONE, kRules_Tavion_New ),
	DF3_SPAWN_ROW( "NPC_Alora",                 true,  DF3_NPCSPAWN_NONE, kRules_Alora ),
	DF3_SPAWN_ROW( "NPC_Reelo",                 true,  DF3_NPCSPAWN_NONE, kRules_Reelo ),
	{ "NPC_Galak",                              true,  DF3_NPCSPAWN_GALAK, nullptr, 0 },
	DF3_SPAWN_ROW( "NPC_Desann",                true,  DF3_NPCSPAWN_NONE, kRules_Desann ),
	DF3_SPAWN_ROW( "NPC_Rax",                   true,  DF3_NPCSPAWN_NONE, kRules_Rax ),
	DF3_SPAWN_ROW( "NPC_BobaFett",              true,  DF3_NPCSPAWN_NONE, kRules_BobaFett ),
	DF3_SPAWN_ROW( "NPC_Ragnos",                true,  DF3_NPCSPAWN_NONE, kRules_Ragnos ),
	DF3_SPAWN_ROW( "NPC_Lannik_Racto",          true,  DF3_NPCSPAWN_NONE, kRules_Lannik_Racto ),
	DF3_SPAWN_ROW( "NPC_Kothos",                true,  DF3_NPCSPAWN_NONE, kRules_Kothos ),
	DF3_SPAWN_ROW( "NPC_Chewbacca",             true,  DF3_NPCSPAWN_NONE, kRules_Chewbacca ),
	DF3_SPAWN_ROW( "NPC_Bartender",             true,  DF3_NPCSPAWN_NONE, kRules_Bartender ),
	DF3_SPAWN_ROW( "NPC_MorganKatarn",          true,  DF3_NPCSPAWN_NONE, kRules_MorganKatarn ),
	{ "NPC_Jedi",                               false, DF3_NPCSPAWN_JEDI, nullptr, 0 },
	DF3_SPAWN_ROW( "NPC_Prisoner",              false, DF3_NPCSPAWN_NONE, kRules_Prisoner ),
	DF3_SPAWN_ROW( "NPC_Merchant",              true,  DF3_NPCSPAWN_NONE, kRules_Merchant ),
	{ "NPC_Rebel",                              false, DF3_NPCSPAWN_REBEL, nullptr, 0 },
	DF3_SPAWN_ROW( "NPC_Human_Merc",            false, DF3_NPCSPAWN_HUMAN_MERC, kRules_Human_Merc ),
	DF3_SPAWN_ROW( "NPC_Stormtrooper",          true,  DF3_NPCSPAWN_NONE, kRules_Stormtrooper ),
	DF3_SPAWN_ROW( "NPC_StormtrooperOfficer",   true,  DF3_NPCSPAWN_STORMTROOPER_OFFICER, kRules_Stormtrooper ),
	DF3_SPAWN_ROW( "NPC_Snowtrooper",           true,  DF3_NPCSPAWN_NONE, kRules_Snowtrooper ),
	DF3_SPAWN_ROW( "NPC_Tie_Pilot",             true,  DF3_NPCSPAWN_NONE, kRules_Tie_Pilot ),
	DF3_SPAWN_ROW( "NPC_RocketTrooper",         false, DF3_NPCSPAWN_NONE, kRules_RocketTrooper ),
	DF3_SPAWN_ROW( "NPC_HazardTrooper",         false, DF3_NPCSPAWN_NONE, kRules_HazardTrooper ),
	DF3_SPAWN_ROW( "NPC_Ugnaught",              false, DF3_NPCSPAWN_NONE, kRules_Ugnaught ),
	DF3_SPAWN_ROW( "NPC_Jawa",                  false, DF3_NPCSPAWN_NONE, kRules_Jawa ),
	DF3_SPAWN_ROW( "NPC_Gran",                  false, DF3_NPCSPAWN_NONE, kRules_Gran ),
	DF3_SPAWN_ROW( "NPC_Rodian",                false, DF3_NPCSPAWN_NONE, kRules_Rodian ),
	DF3_SPAWN_ROW( "NPC_Weequay",               false, DF3_NPCSPAWN_NONE, kRules_Weequay ),
	DF3_SPAWN_ROW( "NPC_Trandoshan",            false, DF3_NPCSPAWN_NONE, kRules_Trandoshan ),
	DF3_SPAWN_ROW( "NPC_Tusken",                false, DF3_NPCSPAWN_NONE, kRules_Tusken ),
	DF3_SPAWN_ROW( "NPC_Noghri",                false, DF3_NPCSPAWN_NONE, kRules_Noghri ),
	DF3_SPAWN_ROW( "NPC_SwampTrooper",          false, DF3_NPCSPAWN_NONE, kRules_SwampTrooper ),
	DF3_SPAWN_ROW( "NPC_Imperial",              false, DF3_NPCSPAWN_NONE, kRules_Imperial ),
	{ "NPC_ImpWorker",                          false, DF3_NPCSPAWN_IMPWORKER, nullptr, 0 },
	DF3_SPAWN_ROW( "NPC_BespinCop",             false, DF3_NPCSPAWN_NONE, kRules_BespinCop ),
	DF3_SPAWN_ROW( "NPC_Reborn",                false, DF3_NPCSPAWN_NONE, kRules_Reborn ),
	DF3_SPAWN_ROW( "NPC_Reborn_New",            false, DF3_NPCSPAWN_NONE, kRules_Reborn_New ),
	DF3_SPAWN_ROW( "NPC_Cultist_Saber",         false, DF3_NPCSPAWN_NONE, kRules_Cultist_Saber ),
	DF3_SPAWN_ROW( "NPC_Cultist_Saber_Powers",  false, DF3_NPCSPAWN_NONE, kRules_Cultist_Saber_Powers ),
	{ "NPC_Cultist",                            false, DF3_NPCSPAWN_CULTIST, nullptr, 0 },
	DF3_SPAWN_ROW( "NPC_Cultist_Commando",      false, DF3_NPCSPAWN_NONE, kRules_Cultist_Commando ),
	DF3_SPAWN_ROW( "NPC_Cultist_Destroyer",     true,  DF3_NPCSPAWN_NONE, kRules_Cultist_Destroyer ),
	DF3_SPAWN_ROW( "NPC_ShadowTrooper",         false, DF3_NPCSPAWN_NONE, kRules_ShadowTrooper ),
	DF3_SPAWN_ROW( "NPC_Saboteur",              false, DF3_NPCSPAWN_NONE, kRules_Saboteur ),
	DF3_SPAWN_ROW( "NPC_Monster_Murjj",         true,  DF3_NPCSPAWN_NONE, kRules_Monster_Murjj ),
	DF3_SPAWN_ROW( "NPC_Monster_Swamp",         true,  DF3_NPCSPAWN_NONE, kRules_Monster_Swamp ),
	DF3_SPAWN_ROW( "NPC_Monster_Howler",        true,  DF3_NPCSPAWN_NONE, kRules_Monster_Howler ),
	DF3_SPAWN_ROW( "NPC_Monster_Rancor",        true,  DF3_NPCSPAWN_NONE, kRules_Monster_Rancor ),
	DF3_SPAWN_ROW( "NPC_Monster_Mutant_Rancor", true,  DF3_NPCSPAWN_NONE, kRules_Monster_Mutant_Rancor ),
	DF3_SPAWN_ROW( "NPC_Monster_Wampa",         true,  DF3_NPCSPAWN_NONE, kRules_Monster_Wampa ),
	DF3_SPAWN_ROW( "NPC_MineMonster",           true,  DF3_NPCSPAWN_NONE, kRules_MineMonster ),
	DF3_SPAWN_ROW( "NPC_Monster_Claw",          true,  DF3_NPCSPAWN_NONE, kRules_Monster_Claw ),
	DF3_SPAWN_ROW( "NPC_Monster_Glider",        true,  DF3_NPCSPAWN_NONE, kRules_Monster_Glider ),
	DF3_SPAWN_ROW( "NPC_Monster_Flier2",        true,  DF3_NPCSPAWN_NONE, kRules_Monster_Flier2 ),
	DF3_SPAWN_ROW( "NPC_Monster_Lizard",        true,  DF3_NPCSPAWN_NONE, kRules_Monster_Lizard ),
	DF3_SPAWN_ROW( "NPC_Monster_Fish",          true,  DF3_NPCSPAWN_NONE, kRules_Monster_Fish ),
	DF3_SPAWN_ROW( "NPC_Monster_Sand_Creature", true,  DF3_NPCSPAWN_NONE, kRules_Monster_Sand_Creature ),
	DF3_SPAWN_ROW( "NPC_Droid_Interrogator",    true,  DF3_NPCSPAWN_NONE, kRules_Droid_Interrogator ),
	DF3_SPAWN_ROW( "NPC_Droid_Probe",           true,  DF3_NPCSPAWN_NONE, kRules_Droid_Probe ),
	DF3_SPAWN_ROW( "NPC_Droid_Mark1",           true,  DF3_NPCSPAWN_NONE, kRules_Droid_Mark1 ),
	DF3_SPAWN_ROW( "NPC_Droid_Mark2",           true,  DF3_NPCSPAWN_NONE, kRules_Droid_Mark2 ),
	DF3_SPAWN_ROW( "NPC_Droid_ATST",            true,  DF3_NPCSPAWN_NONE, kRules_Droid_ATST ),
	DF3_SPAWN_ROW( "NPC_Droid_Remote",          true,  DF3_NPCSPAWN_NONE, kRules_Droid_Remote ),
	DF3_SPAWN_ROW( "NPC_Droid_Seeker",          true,  DF3_NPCSPAWN_NONE, kRules_Droid_Seeker ),
	DF3_SPAWN_ROW( "NPC_Droid_Sentry",          true,  DF3_NPCSPAWN_NONE, kRules_Droid_Sentry ),
	DF3_SPAWN_ROW( "NPC_Droid_Gonk",            true,  DF3_NPCSPAWN_NONE, kRules_Droid_Gonk ),
	DF3_SPAWN_ROW( "NPC_Droid_Mouse",           true,  DF3_NPCSPAWN_NONE, kRules_Droid_Mouse ),
	DF3_SPAWN_ROW( "NPC_Droid_R2D2",            true,  DF3_NPCSPAWN_NONE, kRules_Droid_R2D2 ),
	DF3_SPAWN_ROW( "NPC_Droid_R5D2",            true,  DF3_NPCSPAWN_NONE, kRules_Droid_R5D2 ),
	DF3_SPAWN_ROW( "NPC_Droid_Protocol",        true,  DF3_NPCSPAWN_NONE, kRules_Droid_Protocol ),
	DF3_SPAWN_ROW( "NPC_Droid_Assassin",        false, DF3_NPCSPAWN_NONE, kRules_Droid_Assassin ),
	DF3_SPAWN_ROW( "NPC_Droid_Saber",           false, DF3_NPCSPAWN_NONE, kRules_Droid_Saber ),
	// Legacy RMG classname aliases from g_spawn.cpp
	DF3_SPAWN_ROW( "NPC_Colombian_Soldier",         false, DF3_NPCSPAWN_NONE, kRules_Reborn ),
	DF3_SPAWN_ROW( "NPC_Colombian_Rebel",           false, DF3_NPCSPAWN_NONE, kRules_Reborn ),
	DF3_SPAWN_ROW( "NPC_Colombian_EmplacedGunner",  false, DF3_NPCSPAWN_NONE, kRules_ShadowTrooper ),
	DF3_SPAWN_ROW( "NPC_Manuel_Vergara_RMG",        true,  DF3_NPCSPAWN_NONE, kRules_Desann ),
};

#undef DF3_SPAWN_ROW

static constexpr size_t kDf3NpcSpawnTableCount = sizeof( kDf3NpcSpawnTable ) / sizeof( kDf3NpcSpawnTable[0] );

template <typename RandFn>
inline const char *DF3_EvalNpcSpawnRules( const df3NpcSpawnRule_t *rules, int ruleCount, int spawnflags, RandFn &&randRange )
{
	for ( int i = 0; i < ruleCount; ++i )
	{
		const df3NpcSpawnRule_t &r = rules[i];
		if ( r.flagMask == 0 || ( ( spawnflags & r.flagMask ) == r.flagMask ) )
		{
			if ( r.pool && r.poolCount > 0 )
			{
				int idx = randRange( 0, r.poolCount - 1 );
				if ( idx < 0 || idx >= r.poolCount )
				{
					idx = 0;
				}
				return r.pool[idx];
			}
			return r.fixedType;
		}
	}
	return nullptr;
}

template <typename RandFn, typename PickRebelFn, typename PickWorkerFn>
inline df3NpcSpawnResult_t DF3_ResolveNpcSpawnType(
	const char *classname,
	int spawnflags,
	const char *existingNpcType,
	bool hasMessage,
	RandFn &&randRange,
	const char *charModel,
	PickRebelFn &&pickRebel,
	PickWorkerFn &&pickImpWorker )
{
	df3NpcSpawnResult_t res = { false, existingNpcType, spawnflags, false };
	if ( !classname || !classname[0] )
	{
		return res;
	}

	const df3NpcSpawnEntry_t *entry = nullptr;
	for ( size_t i = 0; i < kDf3NpcSpawnTableCount; ++i )
	{
		if ( strcmp( kDf3NpcSpawnTable[i].classname, classname ) == 0 )
		{
			entry = &kDf3NpcSpawnTable[i];
			break;
		}
	}
	if ( !entry )
	{
		return res;
	}

	res.matched = true;
	const bool shouldSet = entry->overrideExisting || !existingNpcType;
	if ( !shouldSet )
	{
		return res;
	}

	switch ( entry->special )
	{
	case DF3_NPCSPAWN_GALAK:
		if ( spawnflags & 1 )
		{
			res.npcType = "Galak_Mech";
			res.precacheGalakMech = true;
		}
		else
		{
			res.npcType = "Galak";
		}
		return res;

	case DF3_NPCSPAWN_JEDI:
		if ( spawnflags & 4 )
		{
			int sanity = 20;
			while ( sanity-- > 0 )
			{
				int idx = randRange( 0, 11 );
				if ( idx < 0 || idx > 11 )
				{
					idx = 11;
				}
				res.npcType = kNpcPool_JediRandom[idx];
				if ( charModel && charModel[0] && strstr( res.npcType, charModel ) != nullptr )
				{
					continue;
				}
				break;
			}
		}
		else if ( spawnflags & 2 )
		{
			res.npcType = "jedimaster";
		}
		else if ( spawnflags & 1 )
		{
			res.npcType = "jeditrainer";
		}
		else
		{
			res.npcType = randRange( 0, 1 ) ? kNpcPool_JediDefault[0] : kNpcPool_JediDefault[1];
		}
		return res;

	case DF3_NPCSPAWN_REBEL:
		res.npcType = pickRebel();
		return res;

	case DF3_NPCSPAWN_IMPWORKER:
		res.npcType = pickImpWorker();
		return res;

	case DF3_NPCSPAWN_HUMAN_MERC:
		if ( hasMessage )
		{
			res.npcType = "human_merc_key";
			return res;
		}
		res.npcType = DF3_EvalNpcSpawnRules( entry->rules, entry->ruleCount, spawnflags, randRange );
		return res;

	case DF3_NPCSPAWN_STORMTROOPER_OFFICER:
		res.spawnflags |= 1;
		res.npcType = DF3_EvalNpcSpawnRules( entry->rules, entry->ruleCount, res.spawnflags, randRange );
		return res;

	case DF3_NPCSPAWN_CULTIST:
		if ( spawnflags & 1 )
		{
			int styleFlags = 0;
			switch ( randRange( 0, 2 ) )
			{
			case 0: styleFlags |= 1; break;
			case 1: styleFlags |= 2; break;
			default: styleFlags |= 4; break;
			}
			if ( randRange( 0, 1 ) )
			{
				styleFlags |= 8;
			}
			res.spawnflags = styleFlags;
			res.npcType = DF3_EvalNpcSpawnRules(
				kRules_Cultist_Saber,
				(int)( sizeof( kRules_Cultist_Saber ) / sizeof( kRules_Cultist_Saber[0] ) ),
				styleFlags,
				randRange );
		}
		else if ( spawnflags & 2 )
		{
			res.npcType = "cultist_grip";
		}
		else if ( spawnflags & 4 )
		{
			res.npcType = "cultist_lightning";
		}
		else if ( spawnflags & 8 )
		{
			res.npcType = "cultist_drain";
		}
		else
		{
			res.npcType = "cultist";
		}
		return res;

	case DF3_NPCSPAWN_NONE:
	default:
		res.npcType = DF3_EvalNpcSpawnRules( entry->rules, entry->ruleCount, spawnflags, randRange );
		return res;
	}
}

#endif // DF3_NPC_SPAWN_TABLE_H
