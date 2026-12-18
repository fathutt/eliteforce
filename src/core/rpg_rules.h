/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Pure, header-only RPG layer rules for FRC-10 and FRC-11:
// XP curve, skill branches/nodes, combat gate, balanced combat perks (3->4 slots),
// and NG+ modifiers. Zero engine/game runtime dependencies so gamecode, RmlUi,
// and unit tests (tests/rpg_layer_test.cpp) execute the exact same math.

#pragma once

#include <cstdint>
#include <cstring>

// ---------------------------------------------------------------------------
// Constants & Limits
// ---------------------------------------------------------------------------

static constexpr int DF3_RPG_MAX_PERK_SLOTS      = 4;
static constexpr int DF3_RPG_BASE_PERK_SLOTS     = 3;
static constexpr int DF3_RPG_SECRETS_FOR_SLOT4   = 5;

// XP rewards (no enemy respawn / no grind; deterministic per campaign).
static constexpr uint32_t DF3_RPG_XP_SECRET      = 100u;
static constexpr uint32_t DF3_RPG_XP_OBJECTIVE   = 150u;
static constexpr uint32_t DF3_RPG_XP_MINIBOSS    = 125u;
static constexpr uint32_t DF3_RPG_XP_BOSS        = 300u;

// XP curve: 250 XP for 1st XP-derived SP, +50 per SP, capped at 600 XP.
static constexpr uint32_t DF3_RPG_XP_BASE_STEP   = 250u;
static constexpr uint32_t DF3_RPG_XP_STEP_INC    = 50u;
static constexpr uint32_t DF3_RPG_XP_STEP_CAP    = 600u;

// In-combat cooldown after taking or dealing damage (5 seconds in microseconds).
static constexpr int64_t DF3_RPG_COMBAT_COOLDOWN_US = 5000000LL;

// ---------------------------------------------------------------------------
// Skill Branches & Passive Nodes (FRC-10)
// ---------------------------------------------------------------------------

typedef enum {
	DF3_BRANCH_SABER = 0,
	DF3_BRANCH_FORCE = 1,
	DF3_BRANCH_SURVIVAL = 2
} df3SkillBranch_t;

typedef enum {
	DF3_NODE_PERFECT_PARRY = 0, // Lightsaber: wider parry/deflect counter window, +20% counter damage
	DF3_NODE_GUARD_BREAK   = 1, // Lightsaber: +25% saber stagger/knockback vs blocking enemies
	DF3_NODE_TOUGHNESS_1   = 2, // Survival: +15 max health
	DF3_NODE_TOUGHNESS_2   = 3, // Survival: +30 max health total (requires TOUGHNESS_1)
	DF3_NODE_SHIELD_1      = 4, // Survival: +15 max armor
	DF3_NODE_SHIELD_2      = 5, // Survival: +30 max armor total (requires SHIELD_1)
	DF3_NODE_FORCE_FLOW    = 6, // Survival: +20% Force regeneration speed
	DF3_NODE_FIELD_MEDIC   = 7, // Survival: +35% bacta/medpack efficiency
	DF3_NODE_MERC_FOCUS    = 8, // Survival: -25% blaster spread, +15% blaster tempo
	DF3_NODE_COUNT         = 9
} df3SkillNodeId_t;

typedef struct {
	int         id;
	int         branch;       // df3SkillBranch_t
	int         prereqNode;   // -1 if none
	int         requiresSaber;// 1 if gated behind saber unlock in JO
	int         costSp;       // SP cost (1)
	const char *name;
	const char *desc;
} df3SkillNodeDef_t;

static constexpr df3SkillNodeDef_t DF3_SKILL_NODES[DF3_NODE_COUNT] = {
	{ DF3_NODE_PERFECT_PARRY, DF3_BRANCH_SABER,    -1,                  1, 1, "Perfect Parry",    "Wider deflect counter window; +20% counter-strike damage" },
	{ DF3_NODE_GUARD_BREAK,   DF3_BRANCH_SABER,    -1,                  1, 1, "Guard Break",      "+25% saber stagger and pushback against blocking foes" },
	{ DF3_NODE_TOUGHNESS_1,   DF3_BRANCH_SURVIVAL, -1,                  0, 1, "Conditioning I",   "+15 maximum health" },
	{ DF3_NODE_TOUGHNESS_2,   DF3_BRANCH_SURVIVAL, DF3_NODE_TOUGHNESS_1,0, 1, "Conditioning II",  "+30 maximum health total" },
	{ DF3_NODE_SHIELD_1,      DF3_BRANCH_SURVIVAL, -1,                  0, 1, "Shield Capacity I","+15 maximum armor" },
	{ DF3_NODE_SHIELD_2,      DF3_BRANCH_SURVIVAL, DF3_NODE_SHIELD_1,   0, 1, "Shield Capacity II","+30 maximum armor total" },
	{ DF3_NODE_FORCE_FLOW,    DF3_BRANCH_SURVIVAL, -1,                  0, 1, "Force Flow",       "+20% Force regeneration rate outside casting" },
	{ DF3_NODE_FIELD_MEDIC,   DF3_BRANCH_SURVIVAL, -1,                  0, 1, "Field Medic",      "+35% bacta and medpack healing efficiency" },
	{ DF3_NODE_MERC_FOCUS,    DF3_BRANCH_SURVIVAL, -1,                  0, 1, "Mercenary Focus",  "-25% blaster spread and +15% blaster fire tempo" }
};

// ---------------------------------------------------------------------------
// Class A Combat Perks & Class B NG+ Modifiers (FRC-11)
// ---------------------------------------------------------------------------

typedef enum {
	DF3_PERK_NONE            = 0,
	DF3_PERK_SORESU_WALL     = 1,  // g_saberAutoBlocking (extra Force drain, -15% own saber dmg)
	DF3_PERK_ATARU_WHIRLWIND = 2,  // g_saberAnimSpeed + g_saberMoveSpeed (+15%, +Force cost)
	DF3_PERK_LAST_STAND      = 3,  // bounded undying (1x per combat: survive at 1 HP + pushback)
	DF3_PERK_SABOTEUR_SHADOW = 4,  // bounded notarget (-40% AI detection while crouched, breaks on attack)
	DF3_PERK_HEAVY_IMPULSE   = 5,  // g_knockback (+40% outgoing knockback, +15% incoming)
	DF3_PERK_LIGHT_STEP      = 6,  // g_gravity + g_speed (-10% Force-jump gravity, +12% move speed)
	DF3_PERK_LOCK_MASTER     = 7,  // g_saberLockRandomNess (2x lock frequency + lock press advantage)
	DF3_PERK_TROPHY_BLADE    = 8,  // g_saberPickuppableDroppedSabers (pick up dropped enemy sabers)
	DF3_PERK_PURE_DUELIST    = 9,  // g_saberRestrictForce (blocks offensive Force, +25% saber dmg)
	DF3_PERK_SNIPER_BOLT     = 10, // +50% damage on first aimed blaster shot after 1.5s pause
	DF3_PERK_COUNT           = 11
} df3PerkId_t;

typedef struct {
	int         id;
	int         requiresSaber; // 1 if saber-focused perk
	const char *name;
	const char *pros;
	const char *cons;
} df3PerkDef_t;

static constexpr df3PerkDef_t DF3_PERK_DEFS[DF3_PERK_COUNT] = {
	{ DF3_PERK_NONE,            0, "None",              "", "" },
	{ DF3_PERK_SORESU_WALL,     1, "Soresu Wall",       "Auto-block blasters and strikes while Force >= 10",           "Drains extra Force per block; -15% saber damage" },
	{ DF3_PERK_ATARU_WHIRLWIND, 1, "Ataru Whirlwind",   "+15% saber swing speed and combat stride",                    "Drains Force on swings; less defensive margin" },
	{ DF3_PERK_LAST_STAND,      0, "Last Stand",        "Survive one lethal hit per combat at 1 HP with a shockwave",  "Resets only after leaving combat" },
	{ DF3_PERK_SABOTEUR_SHADOW, 0, "Saboteur's Shadow", "-40% enemy detection radius while crouched out of combat",    "Breaks immediately for 3s upon attacking" },
	{ DF3_PERK_HEAVY_IMPULSE,   0, "Heavy Impulse",     "+40% knockback on heavy strikes, blasts, and Force Push",     "+15% incoming knockback" },
	{ DF3_PERK_LIGHT_STEP,      0, "Light Step",        "+12% sprint speed and -10% gravity during Force Jumps",       "Less ground traction on sudden stops" },
	{ DF3_PERK_LOCK_MASTER,     1, "Clinch Master",     "2x saber lock frequency and +25% clinch press strength",      "Locks consume extra Force when broken" },
	{ DF3_PERK_TROPHY_BLADE,    1, "Trophy Blade",      "Pick up and wield dropped enemy lightsabers in combat",       "Dropped sabers are temporary until level change" },
	{ DF3_PERK_PURE_DUELIST,    1, "Pure Duelist",      "+25% lightsaber damage and guard break",                      "Disables Push, Pull, Grip, Lightning, and Drain" },
	{ DF3_PERK_SNIPER_BOLT,     0, "Precision Bolt",    "+50% damage on first blaster shot after 1.5s hold",           "Applies only to single deliberate opening shots" }
};

// Class B NG+ modifier flags (unlocked when campaign is cleared or devMode 1).
static constexpr uint8_t DF3_NG_PURE_BLADE      = ( 1u << 0 ); // Lethal mutual saber combat + dismemberment, no damage cap
static constexpr uint8_t DF3_NG_DARK_REFLECTION = ( 1u << 1 ); // Crimson blade shift when leaning dark

// ---------------------------------------------------------------------------
// Persistent RPG State (serialized in clientSession_t & df3CampaignPlayerState_t)
// ---------------------------------------------------------------------------

typedef struct df3RpgState_s {
	uint32_t xpTotal;
	uint16_t spAvail;
	uint16_t spSpent;
	uint64_t skillNodes;
	uint8_t  perkSlotsMax;
	uint8_t  ngFlags;
	uint16_t equippedPerks[DF3_RPG_MAX_PERK_SLOTS];
	uint16_t secretsAwarded;
	uint8_t  workbenchUnlocked;
	uint8_t  midpointReached;
} df3RpgState_t;

static inline void DF3_RpgInit( df3RpgState_t *rpg )
{
	if ( !rpg ) {
		return;
	}
	std::memset( rpg, 0, sizeof( *rpg ) );
	rpg->perkSlotsMax = DF3_RPG_BASE_PERK_SLOTS;
}

static inline uint32_t DF3_RpgXpStepForLevel( int spFromXpIndex )
{
	if ( spFromXpIndex < 0 ) {
		spFromXpIndex = 0;
	}
	const uint32_t step = DF3_RPG_XP_BASE_STEP + static_cast<uint32_t>( spFromXpIndex ) * DF3_RPG_XP_STEP_INC;
	return ( step > DF3_RPG_XP_STEP_CAP ) ? DF3_RPG_XP_STEP_CAP : step;
}

static inline int DF3_RpgXpToSpCount( uint32_t xpTotal, uint32_t *outCurInLevel, uint32_t *outNeededForLevel )
{
	uint32_t rem = xpTotal;
	int level = 0;
	for ( ;; ) {
		const uint32_t need = DF3_RpgXpStepForLevel( level );
		if ( rem < need ) {
			if ( outCurInLevel ) {
				*outCurInLevel = rem;
			}
			if ( outNeededForLevel ) {
				*outNeededForLevel = need;
			}
			return level;
		}
		rem -= need;
		level++;
	}
}

static inline int DF3_RpgAwardXp( df3RpgState_t *rpg, uint32_t xpDelta )
{
	if ( !rpg || xpDelta == 0 ) {
		return 0;
	}
	const int prevLevel = DF3_RpgXpToSpCount( rpg->xpTotal, nullptr, nullptr );
	if ( UINT32_MAX - rpg->xpTotal < xpDelta ) {
		rpg->xpTotal = UINT32_MAX;
	} else {
		rpg->xpTotal += xpDelta;
	}
	const int newLevel = DF3_RpgXpToSpCount( rpg->xpTotal, nullptr, nullptr );
	const int gainedSp = ( newLevel > prevLevel ) ? ( newLevel - prevLevel ) : 0;
	if ( gainedSp > 0 ) {
		const uint32_t nextAvail = static_cast<uint32_t>( rpg->spAvail ) + static_cast<uint32_t>( gainedSp );
		rpg->spAvail = ( nextAvail > 65535u ) ? 65535u : static_cast<uint16_t>( nextAvail );
	}
	return gainedSp;
}

static inline uint8_t DF3_RpgPerkSlotsForProgress( uint16_t secretsAwarded, uint8_t midpointReached )
{
	if ( midpointReached || secretsAwarded >= DF3_RPG_SECRETS_FOR_SLOT4 ) {
		return DF3_RPG_MAX_PERK_SLOTS;
	}
	return DF3_RPG_BASE_PERK_SLOTS;
}

static inline void DF3_RpgRefreshSlotCap( df3RpgState_t *rpg )
{
	if ( !rpg ) {
		return;
	}
	const uint8_t cap = DF3_RpgPerkSlotsForProgress( rpg->secretsAwarded, rpg->midpointReached );
	if ( cap > rpg->perkSlotsMax ) {
		rpg->perkSlotsMax = cap;
	}
	if ( rpg->perkSlotsMax < DF3_RPG_BASE_PERK_SLOTS ) {
		rpg->perkSlotsMax = DF3_RPG_BASE_PERK_SLOTS;
	}
	if ( rpg->perkSlotsMax > DF3_RPG_MAX_PERK_SLOTS ) {
		rpg->perkSlotsMax = DF3_RPG_MAX_PERK_SLOTS;
	}
}

static inline bool DF3_RpgIsInCombat( bool hasActiveHostile, bool inSaberLock,
	int64_t nowUs, int64_t lastCombatUs, int64_t cooldownUs = DF3_RPG_COMBAT_COOLDOWN_US )
{
	if ( hasActiveHostile || inSaberLock ) {
		return true;
	}
	if ( lastCombatUs > 0 && nowUs >= lastCombatUs && ( nowUs - lastCombatUs ) < cooldownUs ) {
		return true;
	}
	return false;
}

static inline bool DF3_RpgHasNode( const df3RpgState_t *rpg, int nodeId )
{
	if ( !rpg || nodeId < 0 || nodeId >= DF3_NODE_COUNT ) {
		return false;
	}
	return ( rpg->skillNodes & ( 1ULL << nodeId ) ) != 0ULL;
}

static inline bool DF3_RpgCanBuyNode( const df3RpgState_t *rpg, int nodeId, bool inCombat, bool saberUnlocked )
{
	if ( !rpg || inCombat || nodeId < 0 || nodeId >= DF3_NODE_COUNT ) {
		return false;
	}
	if ( DF3_RpgHasNode( rpg, nodeId ) ) {
		return false;
	}
	const df3SkillNodeDef_t &def = DF3_SKILL_NODES[nodeId];
	if ( def.requiresSaber && !saberUnlocked ) {
		return false;
	}
	if ( def.prereqNode >= 0 && !DF3_RpgHasNode( rpg, def.prereqNode ) ) {
		return false;
	}
	return rpg->spAvail >= static_cast<uint16_t>( def.costSp );
}

static inline bool DF3_RpgBuyNode( df3RpgState_t *rpg, int nodeId, bool inCombat, bool saberUnlocked )
{
	if ( !DF3_RpgCanBuyNode( rpg, nodeId, inCombat, saberUnlocked ) ) {
		return false;
	}
	const uint16_t cost = static_cast<uint16_t>( DF3_SKILL_NODES[nodeId].costSp );
	rpg->spAvail -= cost;
	rpg->spSpent += cost;
	rpg->skillNodes |= ( 1ULL << nodeId );
	return true;
}

static inline int DF3_RpgResetNodes( df3RpgState_t *rpg, bool inCombat )
{
	if ( !rpg || inCombat || rpg->skillNodes == 0ULL ) {
		return 0;
	}
	int refunded = 0;
	for ( int i = 0; i < DF3_NODE_COUNT; i++ ) {
		if ( rpg->skillNodes & ( 1ULL << i ) ) {
			refunded += DF3_SKILL_NODES[i].costSp;
		}
	}
	rpg->skillNodes = 0ULL;
	rpg->spAvail = static_cast<uint16_t>( rpg->spAvail + refunded );
	rpg->spSpent = ( rpg->spSpent >= refunded ) ? static_cast<uint16_t>( rpg->spSpent - refunded ) : 0u;
	return refunded;
}

static inline bool DF3_RpgHasPerk( const df3RpgState_t *rpg, int perkId )
{
	if ( !rpg || perkId <= DF3_PERK_NONE || perkId >= DF3_PERK_COUNT ) {
		return false;
	}
	const int cap = ( rpg->perkSlotsMax > DF3_RPG_MAX_PERK_SLOTS ) ? DF3_RPG_MAX_PERK_SLOTS : rpg->perkSlotsMax;
	for ( int i = 0; i < cap; i++ ) {
		if ( rpg->equippedPerks[i] == static_cast<uint16_t>( perkId ) ) {
			return true;
		}
	}
	return false;
}

static inline int DF3_RpgEquippedPerkCount( const df3RpgState_t *rpg )
{
	if ( !rpg ) {
		return 0;
	}
	int count = 0;
	const int cap = ( rpg->perkSlotsMax > DF3_RPG_MAX_PERK_SLOTS ) ? DF3_RPG_MAX_PERK_SLOTS : rpg->perkSlotsMax;
	for ( int i = 0; i < cap; i++ ) {
		if ( rpg->equippedPerks[i] > DF3_PERK_NONE && rpg->equippedPerks[i] < DF3_PERK_COUNT ) {
			count++;
		}
	}
	return count;
}

static inline bool DF3_RpgTogglePerk( df3RpgState_t *rpg, int perkId, bool inCombat )
{
	if ( !rpg || inCombat || perkId <= DF3_PERK_NONE || perkId >= DF3_PERK_COUNT ) {
		return false;
	}
	DF3_RpgRefreshSlotCap( rpg );
	const int cap = rpg->perkSlotsMax;

	// If already equipped, unequip and compact the slot array.
	for ( int i = 0; i < cap; i++ ) {
		if ( rpg->equippedPerks[i] == static_cast<uint16_t>( perkId ) ) {
			for ( int j = i; j + 1 < cap; j++ ) {
				rpg->equippedPerks[j] = rpg->equippedPerks[j + 1];
			}
			rpg->equippedPerks[cap - 1] = DF3_PERK_NONE;
			return true;
		}
	}

	// Equip into the first free slot within cap.
	for ( int i = 0; i < cap; i++ ) {
		if ( rpg->equippedPerks[i] == DF3_PERK_NONE ) {
			rpg->equippedPerks[i] = static_cast<uint16_t>( perkId );
			return true;
		}
	}
	return false;
}

static inline bool DF3_RpgToggleNgModifier( df3RpgState_t *rpg, uint8_t flag, bool inCombat, bool ngUnlocked )
{
	if ( !rpg || inCombat || !ngUnlocked ) {
		return false;
	}
	const uint8_t allowed = DF3_NG_PURE_BLADE | DF3_NG_DARK_REFLECTION;
	if ( ( flag & allowed ) == 0u ) {
		return false;
	}
	rpg->ngFlags ^= ( flag & allowed );
	return true;
}

// Derived stat bonuses from Survival & Combat nodes.
static inline int DF3_RpgBonusMaxHealth( const df3RpgState_t *rpg )
{
	if ( DF3_RpgHasNode( rpg, DF3_NODE_TOUGHNESS_2 ) ) {
		return 30;
	}
	if ( DF3_RpgHasNode( rpg, DF3_NODE_TOUGHNESS_1 ) ) {
		return 15;
	}
	return 0;
}

static inline int DF3_RpgBonusMaxArmor( const df3RpgState_t *rpg )
{
	if ( DF3_RpgHasNode( rpg, DF3_NODE_SHIELD_2 ) ) {
		return 30;
	}
	if ( DF3_RpgHasNode( rpg, DF3_NODE_SHIELD_1 ) ) {
		return 15;
	}
	return 0;
}
