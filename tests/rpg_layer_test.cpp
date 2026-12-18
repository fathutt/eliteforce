/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for FRC-10 & FRC-11 RPG layer rules (src/core/rpg_rules.h)
// and campaign floor invariant (src/core/force_floor.h).

#include "src/core/rpg_rules.h"
#include "src/core/force_floor.h"

#include <cstdio>
#include <cstdlib>

namespace
{

int g_checks = 0;
int g_fails = 0;

void Check( bool cond, const char *msg )
{
	g_checks++;
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		g_fails++;
	}
}

void TestXpCurveAndAward( void )
{
	df3RpgState_t rpg;
	DF3_RpgInit( &rpg );
	Check( rpg.xpTotal == 0 && rpg.spAvail == 0 && rpg.spSpent == 0, "init zeroes xp and sp" );
	Check( rpg.perkSlotsMax == 3, "init starts with 3 perk slots" );

	// Step curve: 250, 300, 350, 400, 450, 500, 550, 600, 600...
	Check( DF3_RpgXpStepForLevel( 0 ) == 250u, "level 0 step is 250" );
	Check( DF3_RpgXpStepForLevel( 1 ) == 300u, "level 1 step is 300" );
	Check( DF3_RpgXpStepForLevel( 7 ) == 600u, "level 7 hits 600 cap" );
	Check( DF3_RpgXpStepForLevel( 20 ) == 600u, "high levels remain capped at 600" );

	// Partial XP does not grant SP yet.
	Check( DF3_RpgAwardXp( &rpg, 100u ) == 0, "100 XP secret gives 0 SP initially" );
	uint32_t cur = 0, need = 0;
	Check( DF3_RpgXpToSpCount( rpg.xpTotal, &cur, &need ) == 0, "still 0 SP earned" );
	Check( cur == 100u && need == 250u, "progress is 100/250" );

	// Crossing 250 grants 1 SP; remainder carries cleanly into 300 step.
	Check( DF3_RpgAwardXp( &rpg, 150u ) == 1, "+150 XP objective crosses 250 -> +1 SP" );
	Check( rpg.spAvail == 1 && rpg.xpTotal == 250u, "spAvail == 1, xpTotal == 250" );
	Check( DF3_RpgXpToSpCount( rpg.xpTotal, &cur, &need ) == 1, "1 SP earned from XP" );
	Check( cur == 0u && need == 300u, "next step is 0/300" );

	// Large award crossing multiple levels (250 + 700 = 950 -> 250 + 300 + 350 = 900 -> +2 SP, 50/400).
	Check( DF3_RpgAwardXp( &rpg, 700u ) == 2, "+700 XP crosses two thresholds (+2 SP)" );
	Check( rpg.spAvail == 3 && rpg.xpTotal == 950u, "spAvail == 3, xpTotal == 950" );
	Check( DF3_RpgXpToSpCount( rpg.xpTotal, &cur, &need ) == 3, "3 SP earned total" );
	Check( cur == 50u && need == 400u, "progress is 50/400" );

	// Zero delta is a no-op.
	Check( DF3_RpgAwardXp( &rpg, 0u ) == 0 && rpg.spAvail == 3, "zero XP delta is no-op" );
}

void TestForceFloorInvariant( void )
{
	// Player raised power to 3, next map script floor asks for 1 -> keeps 3.
	Check( DF3_ForceFloorLevel( 1, 3, 1, 1 ) == 3, "floor keeps player level 3 above script 1" );
	// Player has 1, next map script floor asks for 2 -> raises to 2.
	Check( DF3_ForceFloorLevel( 2, 1, 1, 1 ) == 2, "floor raises player level 1 to script 2" );
	// Script explicitly strips power (0, e.g. cutscene/capture) -> temporary 0 allowed.
	Check( DF3_ForceFloorLevel( 0, 3, 1, 1 ) == 0, "temporary script strip (0) passes through" );
	// Non-player NPCs always take exact script level.
	Check( DF3_ForceFloorLevel( 1, 3, 1, 0 ) == 1, "NPC ignores manual floor" );
}

void TestInCombatGate( void )
{
	const int64_t t0 = 10000000LL; // 10s
	Check( !DF3_RpgIsInCombat( false, false, t0, 0 ), "calm out of combat" );
	Check( DF3_RpgIsInCombat( true, false, t0, 0 ), "active hostile triggers in_combat" );
	Check( DF3_RpgIsInCombat( false, true, t0, 0 ), "saber lock triggers in_combat" );
	Check( DF3_RpgIsInCombat( false, false, t0 + 4999999LL, t0 ), "within 5s cooldown stays in_combat" );
	Check( !DF3_RpgIsInCombat( false, false, t0 + 5000000LL, t0 ), "at 5s cooldown exits in_combat" );
	Check( !DF3_RpgIsInCombat( false, false, t0 + 9000000LL, t0 ), "past cooldown exits in_combat" );
}

void TestSkillNodesAndReset( void )
{
	df3RpgState_t rpg;
	DF3_RpgInit( &rpg );
	rpg.spAvail = 5;

	// Saber node blocked when saber branch not unlocked (JO Act I).
	Check( !DF3_RpgBuyNode( &rpg, DF3_NODE_PERFECT_PARRY, false, false ), "saber node locked before Valley" );
	Check( rpg.spAvail == 5, "failed saber purchase keeps SP" );

	// Prereq enforced: Conditioning II requires Conditioning I.
	Check( !DF3_RpgBuyNode( &rpg, DF3_NODE_TOUGHNESS_2, false, false ), "Conditioning II blocked without I" );

	// Combat gate blocks node purchase.
	Check( !DF3_RpgBuyNode( &rpg, DF3_NODE_TOUGHNESS_1, true, false ), "in_combat blocks node purchase" );

	// Valid survival purchases out of combat.
	Check( DF3_RpgBuyNode( &rpg, DF3_NODE_TOUGHNESS_1, false, false ), "buy Conditioning I" );
	Check( DF3_RpgBonusMaxHealth( &rpg ) == 15, "Conditioning I grants +15 HP" );
	Check( DF3_RpgBuyNode( &rpg, DF3_NODE_TOUGHNESS_2, false, false ), "buy Conditioning II" );
	Check( DF3_RpgBonusMaxHealth( &rpg ) == 30, "Conditioning II grants +30 HP" );
	Check( !DF3_RpgBuyNode( &rpg, DF3_NODE_TOUGHNESS_2, false, false ), "duplicate buy refused" );

	Check( DF3_RpgBuyNode( &rpg, DF3_NODE_SHIELD_1, false, false ), "buy Shield I" );
	Check( DF3_RpgBonusMaxArmor( &rpg ) == 15, "Shield I grants +15 armor" );
	Check( DF3_RpgBuyNode( &rpg, DF3_NODE_SHIELD_2, false, false ), "buy Shield II" );
	Check( DF3_RpgBonusMaxArmor( &rpg ) == 30, "Shield II grants +30 armor" );

	// Saber node succeeds once unlocked.
	Check( DF3_RpgBuyNode( &rpg, DF3_NODE_PERFECT_PARRY, false, true ), "saber node unlocks after Valley" );
	Check( rpg.spAvail == 0 && rpg.spSpent == 5, "spent 5 SP cleanly" );

	// Reset blocked in combat, succeeds out of combat and refunds all 5 SP.
	Check( DF3_RpgResetNodes( &rpg, true ) == 0, "reset blocked in combat" );
	Check( DF3_RpgResetNodes( &rpg, false ) == 5, "reset refunds 5 SP out of combat" );
	Check( rpg.spAvail == 5 && rpg.spSpent == 0 && rpg.skillNodes == 0ULL, "state fully refunded" );
	Check( DF3_RpgBonusMaxHealth( &rpg ) == 0 && DF3_RpgBonusMaxArmor( &rpg ) == 0, "bonuses cleared on reset" );
}

void TestPerksAndNgModifiers( void )
{
	df3RpgState_t rpg;
	DF3_RpgInit( &rpg );

	// Base cap is 3 slots.
	Check( !DF3_RpgTogglePerk( &rpg, DF3_PERK_LAST_STAND, true ), "perk equip blocked in combat" );
	Check( DF3_RpgTogglePerk( &rpg, DF3_PERK_LAST_STAND, false ), "equip slot 1" );
	Check( DF3_RpgTogglePerk( &rpg, DF3_PERK_LIGHT_STEP, false ), "equip slot 2" );
	Check( DF3_RpgTogglePerk( &rpg, DF3_PERK_SNIPER_BOLT, false ), "equip slot 3" );
	Check( DF3_RpgEquippedPerkCount( &rpg ) == 3, "3 perks equipped" );
	Check( !DF3_RpgTogglePerk( &rpg, DF3_PERK_HEAVY_IMPULSE, false ), "4th perk refused at 3-slot cap" );

	// Unequipping compacts slot array and frees a slot.
	Check( DF3_RpgTogglePerk( &rpg, DF3_PERK_LIGHT_STEP, false ), "unequip middle perk" );
	Check( !DF3_RpgHasPerk( &rpg, DF3_PERK_LIGHT_STEP ), "middle perk removed" );
	Check( DF3_RpgEquippedPerkCount( &rpg ) == 2, "2 perks remain" );
	Check( rpg.equippedPerks[0] == DF3_PERK_LAST_STAND && rpg.equippedPerks[1] == DF3_PERK_SNIPER_BOLT, "slots compacted" );

	// Re-fill slot 3, then unlock 4th slot via 5 secrets.
	Check( DF3_RpgTogglePerk( &rpg, DF3_PERK_HEAVY_IMPULSE, false ), "fill slot 3" );
	rpg.secretsAwarded = DF3_RPG_SECRETS_FOR_SLOT4;
	DF3_RpgRefreshSlotCap( &rpg );
	Check( rpg.perkSlotsMax == 4, "5 secrets unlock 4th perk slot" );
	Check( DF3_RpgTogglePerk( &rpg, DF3_PERK_PURE_DUELIST, false ), "4th perk now equips" );
	Check( DF3_RpgEquippedPerkCount( &rpg ) == 4, "4 perks active" );

	// Midpoint also unlocks 4th slot independently of secrets.
	Check( DF3_RpgPerkSlotsForProgress( 0, 1 ) == 4, "midpoint unlocks 4th slot with 0 secrets" );
	Check( DF3_RpgPerkSlotsForProgress( 4, 0 ) == 3, "4 secrets without midpoint stays at 3 slots" );

	// Invalid perk IDs rejected.
	Check( !DF3_RpgTogglePerk( &rpg, DF3_PERK_NONE, false ), "DF3_PERK_NONE rejected" );
	Check( !DF3_RpgTogglePerk( &rpg, DF3_PERK_COUNT, false ), "out-of-range perk rejected" );

	// NG+ modifiers gated by ngUnlocked and in_combat.
	Check( !DF3_RpgToggleNgModifier( &rpg, DF3_NG_PURE_BLADE, false, false ), "NG+ locked before campaign clear" );
	Check( !DF3_RpgToggleNgModifier( &rpg, DF3_NG_PURE_BLADE, true, true ), "NG+ blocked in combat" );
	Check( DF3_RpgToggleNgModifier( &rpg, DF3_NG_PURE_BLADE, false, true ), "Pure Blade toggles ON" );
	Check( ( rpg.ngFlags & DF3_NG_PURE_BLADE ) != 0, "Pure Blade bit set" );
	Check( DF3_RpgToggleNgModifier( &rpg, DF3_NG_DARK_REFLECTION, false, true ), "Dark Reflection toggles ON" );
	Check( DF3_RpgToggleNgModifier( &rpg, DF3_NG_PURE_BLADE, false, true ), "Pure Blade toggles OFF" );
	Check( ( rpg.ngFlags & DF3_NG_PURE_BLADE ) == 0 && ( rpg.ngFlags & DF3_NG_DARK_REFLECTION ) != 0, "independent NG+ bits" );
}

} // namespace

int main( void )
{
	TestXpCurveAndAward();
	TestForceFloorInvariant();
	TestInCombatGate();
	TestSkillNodesAndReset();
	TestPerksAndNgModifiers();

	if ( g_fails > 0 ) {
		std::fprintf( stderr, "rpg_layer_test: %d/%d checks FAILED\n", g_fails, g_checks );
		return 1;
	}
	std::printf( "rpg_layer_test: %d check(s) passed\n", g_checks );
	return 0;
}
