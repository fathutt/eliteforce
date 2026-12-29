/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/ai_unified.h"
#include "src/game/sim/cloak_system.h"
#include "src/game/sim/eps_grid.h"

#include <cmath>
#include <cstdio>

namespace
{

int gFails = 0;

void Check( bool cond, const char* msg )
{
	if ( !cond )
	{
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFails;
	}
}

void TestNavCostFieldAndCoverIndex()
{
	auto& ai = hz_sim::UnifiedAiSystem::Get();
	ai.Reset();

	hz_sim::NavHazardVolume vac{};
	vac.id = 1;
	vac.kind = hz_sim::NavHazardKind::VacuumBreach;
	vac.origin[0] = 200.0f;
	vac.origin[1] = 0.0f;
	vac.origin[2] = 0.0f;
	vac.radius = 96.0f;
	vac.costMultiplier = 12.0f;
	ai.RegisterHazard( vac );

	const float inside[3] = { 200.0f, 0.0f, 0.0f };
	const float costRomulan = ai.EvaluatePointHazardCost( inside, hz_sim::AiFaction::Romulan );
	const float costBorg = ai.EvaluatePointHazardCost( inside, hz_sim::AiFaction::Borg );
	Check( costRomulan > 5.0f, "Romulan heavily penalizes vacuum breach zone" );
	Check( costBorg < costRomulan * 0.35f, "Borg mag-boots resist vacuum hazard penalty" );

	const float from[3] = { 0.0f, 0.0f, 0.0f };
	const float to[3] = { 400.0f, 0.0f, 0.0f };
	float detour[3]{};
	Check( ai.ComputeHazardDetourPoint( from, to, hz_sim::AiFaction::Romulan, detour ),
		   "ComputeHazardDetourPoint finds clearance around hazard" );
	const float ddx = detour[0] - vac.origin[0];
	const float ddy = detour[1] - vac.origin[1];
	Check( std::sqrt( ddx * ddx + ddy * ddy ) > vac.radius, "Detour point lies outside hazard radius" );

	// CoverIndex directional scoring & exclusive reservation.
	const float covPos[3] = { 80.0f, 40.0f, 0.0f };
	const float covNrm[3] = { 1.0f, 0.0f, 0.0f };
	ai.RegisterCoverSlot( 10, covPos, covNrm );

	const float actorPos[3] = { 0.0f, 0.0f, 0.0f };
	const float threatPos[3] = { 300.0f, 0.0f, 0.0f };
	float coverPos[3]{};
	Check( ai.ReserveBestCover( 101, actorPos, threatPos, 400.0f, coverPos ) == 10,
		   "Actor 101 reserves directional cover slot 10" );
	Check( ai.ReserveBestCover( 102, actorPos, threatPos, 400.0f, coverPos ) < 0,
		   "Actor 102 cannot steal reserved cover slot 10" );
	ai.ReleaseCoverForEntity( 101 );
	Check( ai.ReserveBestCover( 102, actorPos, threatPos, 400.0f, coverPos ) == 10,
		   "Actor 102 claims cover slot after release" );
}

void TestPerceptionAndFactionProfiles()
{
	auto& ai = hz_sim::UnifiedAiSystem::Get();
	ai.Reset();
	auto& eps = hz_sim::EpsGridManager::Get();
	eps.Reset();
	auto& cloak = hz_sim::CloakSystemManager::Get();
	cloak.Reset();

	// Declarative .dfscript faction override.
	const char* profileScript =
		"faction romulan {\n"
		"  cloak_flank_weight 0.95\n"
		"  blackout_vision_scale 0.40\n"
		"}\n";
	Check( ai.LoadFactionProfilesFromText( profileScript ), "LoadFactionProfilesFromText parses .dfscript" );
	Check( std::fabs( ai.GetFactionProfile( hz_sim::AiFaction::Romulan ).cloakFlankWeight - 0.95f ) < 1e-3f,
		   "Romulan cloak_flank_weight loaded" );

	// WorldPerception: blackout reduces vision, cloak reduces vision, tachyon restores it.
	const float obsPos[3] = { 0.0f, 0.0f, 0.0f };
	const float tgtPos[3] = { 300.0f, 0.0f, 0.0f };
	const float baseVis = ai.ComputeEffectiveVisionRange( 1000.0f, obsPos, tgtPos, 5, hz_sim::AiFaction::Romulan );
	eps.ApplyProfile( hz_sim::EpsProfile::StealthBlackout );
	const float blackoutVis = ai.ComputeEffectiveVisionRange( 1000.0f, obsPos, tgtPos, 5, hz_sim::AiFaction::Romulan );
	eps.Reset();
	Check( blackoutVis < baseVis * 0.5f, "Blackout dramatically shrinks Romulan vision range" );

	cloak.SetCloaked( 5, true );
	const float cloakedVis = ai.ComputeEffectiveVisionRange( 1000.0f, obsPos, tgtPos, 5, hz_sim::AiFaction::Generic );
	cloak.SetTachyonTagged( 5, true );
	const float taggedVis = ai.ComputeEffectiveVisionRange( 1000.0f, obsPos, tgtPos, 5, hz_sim::AiFaction::Generic );
	Check( cloakedVis < baseVis * 0.35f, "Cloaked target cuts enemy vision range" );
	Check( taggedVis > cloakedVis * 2.0f, "Tachyon tag restores visibility of cloaked target" );
}

void TestGroupCoordinationAndScriptedRespect()
{
	auto& ai = hz_sim::UnifiedAiSystem::Get();
	ai.Reset();

	// 1. SCRIPTED lock always yields ScriptedOverride without sidecar fighting.
	hz_sim::AiDecisionContext scriptedCtx{};
	scriptedCtx.entNum = 50;
	scriptedCtx.groupId = 1;
	scriptedCtx.faction = hz_sim::AiFaction::Romulan;
	scriptedCtx.scriptedLocked = true;
	scriptedCtx.inCombat = true;
	scriptedCtx.hasThreat = true;
	const auto scriptedIntent = ai.EvaluateActorIntent( scriptedCtx );
	Check( scriptedIntent.action == hz_sim::AiActionKind::ScriptedOverride,
		   "SCRIPTED lock cleanly yields ScriptedOverride" );

	// 2. Klingon charges into melee on shield break.
	hz_sim::AiDecisionContext klingonCtx{};
	klingonCtx.entNum = 60;
	klingonCtx.groupId = 2;
	klingonCtx.faction = hz_sim::AiFaction::Klingon;
	klingonCtx.inCombat = true;
	klingonCtx.hasThreat = true;
	klingonCtx.shieldPct = 0.0f;
	klingonCtx.threatPos[0] = 200.0f;
	klingonCtx.nowSec = 10.0f;
	const auto klingonIntent = ai.EvaluateActorIntent( klingonCtx );
	Check( klingonIntent.action == hz_sim::AiActionKind::MeleeCharge,
		   "Klingon initiates MeleeCharge when shields break" );

	// 3. Romulan cloaks and flanks when assigned Flank role in a multi-member squad.
	hz_sim::AiDecisionContext rom1{};
	rom1.entNum = 70;
	rom1.groupId = 3;
	rom1.faction = hz_sim::AiFaction::Romulan;
	rom1.inCombat = true;
	rom1.hasThreat = true;
	rom1.threatPos[0] = 320.0f;
	rom1.nowSec = 12.0f;
	(void)ai.EvaluateActorIntent( rom1 );

	hz_sim::AiDecisionContext rom2 = rom1;
	rom2.entNum = 71;
	rom2.origin[1] = 64.0f;
	const auto rom2Intent = ai.EvaluateActorIntent( rom2 );
	Check( rom2Intent.action == hz_sim::AiActionKind::FlankCloaked && rom2Intent.requestCloak,
		   "Second Romulan in group executes cloaked flank" );

	// 4. Ally sidesteps player line of fire smoothly.
	hz_sim::AiDecisionContext allyCtx{};
	allyCtx.entNum = 80;
	allyCtx.groupId = hz_sim::UnifiedAiSystem::kPlayerSquadGroupId;
	allyCtx.faction = hz_sim::AiFaction::HazardTeam;
	allyCtx.isPlayerAlly = true;
	allyCtx.origin[0] = 96.0f;
	allyCtx.playerAimingThroughMe = true;
	allyCtx.playerAimDir[0] = 1.0f;
	const auto allyIntent = ai.EvaluateActorIntent( allyCtx );
	Check( allyIntent.action == hz_sim::AiActionKind::AvoidLineOfFire && allyIntent.avoidingLineOfFire,
		   "Hazard Team ally sidesteps player line of fire" );

	// 5. Callout throttle enforces >= 4.0s spacing within a group.
	Check( ai.RequestGroupCallout( 3, hz_sim::AiCalloutKind::Flanking, 20.0f ) == hz_sim::AiCalloutKind::Flanking,
		   "First group callout allowed" );
	Check( ai.RequestGroupCallout( 3, hz_sim::AiCalloutKind::FlushCover, 21.5f ) == hz_sim::AiCalloutKind::None,
		   "Rapid repeat callout throttled" );
	Check( ai.RequestGroupCallout( 3, hz_sim::AiCalloutKind::FlushCover, 25.0f ) == hz_sim::AiCalloutKind::FlushCover,
		   "Callout allowed after cooldown" );
}

} // namespace

int main()
{
	TestNavCostFieldAndCoverIndex();
	TestPerceptionAndFactionProfiles();
	TestGroupCoordinationAndScriptedRespect();
	if ( gFails > 0 )
	{
		std::fprintf( stderr, "ai02_unified_test: %d failures\n", gFails );
		return 1;
	}
	std::printf( "ai02_unified_test: PASS\n" );
	return 0;
}
