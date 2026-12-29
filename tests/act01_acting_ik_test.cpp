/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/actor_acting.h"
#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"
#include "src/server/hz_anim_core.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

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

dfo_model::ModelDef BuildSyntheticBipedModel()
{
	dfo_model::ModelDef md;
	md.name = "models/char/starfleet_tuvok.tik";

	DfoAsset dfo;
	dfo_df3::InitModelDefaults( dfo );

	auto addBone = [&]( const char* name, int32_t parent, float tx, float ty, float tz ) -> int32_t {
		DfoNode n{};
		n.name = name;
		n.parent = parent;
		n.q[0] = 0.0f;
		n.q[1] = 0.0f;
		n.q[2] = 0.0f;
		n.q[3] = 1.0f;
		n.t[0] = tx;
		n.t[1] = ty;
		n.t[2] = tz;
		const int32_t idx = static_cast<int32_t>( dfo.nodes.size() );
		dfo.nodes.push_back( n );
		return idx;
	};

	const int32_t pelvis = addBone( "Bip01 Pelvis", -1, 0.0f, 0.0f, 36.0f );
	const int32_t spine = addBone( "Bip01 Spine", pelvis, 0.0f, 0.0f, 8.0f );
	const int32_t spine1 = addBone( "Bip01 Spine1", spine, 0.0f, 0.0f, 8.0f );
	const int32_t spine2 = addBone( "Bip01 Spine2", spine1, 0.0f, 0.0f, 8.0f );
	const int32_t neck = addBone( "Bip01 Neck", spine2, 0.0f, 0.0f, 6.0f );
	(void)addBone( "Bip01 Head", neck, 0.0f, 0.0f, 6.0f );

	const int32_t clavL = addBone( "Bip01 L Clavicle", spine2, 0.0f, 6.0f, 4.0f );
	const int32_t armL = addBone( "Bip01 L UpperArm", clavL, 0.0f, 6.0f, 0.0f );
	const int32_t foreL = addBone( "Bip01 L Forearm", armL, 12.0f, 0.0f, -4.0f );
	(void)addBone( "Bip01 L Hand", foreL, 12.0f, 0.0f, 0.0f );

	const int32_t clavR = addBone( "Bip01 R Clavicle", spine2, 0.0f, -6.0f, 4.0f );
	const int32_t armR = addBone( "Bip01 R UpperArm", clavR, 0.0f, -6.0f, 0.0f );
	const int32_t foreR = addBone( "Bip01 R Forearm", armR, 12.0f, 0.0f, -4.0f );
	(void)addBone( "Bip01 R Hand", foreR, 12.0f, 0.0f, 0.0f );

	dfo_df3::Extension ext;
	std::string err;
	Check( dfo_anim::Skeleton::FromDfo( dfo, ext, md.skeleton, err ), "Synthetic biped Skeleton::FromDfo succeeds" );

	md.morphNames = {
		"MORPH_LID-LSHUT", "MORPH_LID-RSHUT", "MORPH_BROWS-UP",
		"MORPH_BROW-LDN", "MORPH_BROW-RDN", "MORPH_SMILE",
		"MORPH_JAW_WIDE", "MORPH_A-I"
	};
	md.RebuildIndices();

	return md;
}

void TestActorActingManagerAndVulcanInference()
{
	const uint32_t tuvokFlags = hz_sim::ActorActingManager::InferFacialProfileFlags( "models/char/starfleet_tuvok.tik" );
	Check( ( tuvokFlags & hz_sim::FACIAL_PROFILE_VULCAN_BROW ) != 0, "Tuvok infers FACIAL_PROFILE_VULCAN_BROW" );
	const uint32_t klingonFlags = hz_sim::ActorActingManager::InferFacialProfileFlags( "models/char/klingon_warrior.tik" );
	Check( ( klingonFlags & hz_sim::FACIAL_PROFILE_STERN_SQUINT ) != 0, "Klingon infers FACIAL_PROFILE_STERN_SQUINT" );

	auto& mgr = hz_sim::ActorActingManager::Get();
	mgr.Reset();
	const float pos[3] = { 24.0f, -8.0f, 48.0f };
	const float nrm[3] = { -0.5f, 0.0f, 0.866f };
	mgr.SetActingPose( 7, hz_sim::ActingPoseKind::ConsoleWork );
	mgr.SetHandIkTarget( 7, 1, pos, nrm, 3.0f );
	const auto* st = mgr.FindActor( 7 );
	Check( st != nullptr && st->actingPose == hz_sim::ActingPoseKind::ConsoleWork && st->hasHandIk,
		   "ActorActingManager stores ConsoleWork and Hand IK target" );
}

void TestTwoBoneArmIkAndCharacterPoseStack()
{
	const dfo_model::ModelDef md = BuildSyntheticBipedModel();
	df3::anim::RigBoneCache bones;
	bones.Init( md.skeleton );
	Check( bones.hasArmIkRig[0] && bones.hasArmIkRig[1], "RigBoneCache detects both L and R Arm IK chains" );

	// 1. Direct SolveTwoBoneArmIK reach accuracy + tap cycle firing.
	std::vector<dfo_anim::BonePose> localPoses;
	dfo_anim::FillRestPose( md.skeleton, localPoses );
	df3::anim::ArmIkInput armIn{};
	armIn.enabled = true;
	armIn.side = 1; // right hand
	armIn.targetModelPos[0] = 18.0f;
	armIn.targetModelPos[1] = -10.0f;
	armIn.targetModelPos[2] = 56.0f;
	armIn.targetModelNormal[0] = -0.35f;
	armIn.targetModelNormal[1] = 0.0f;
	armIn.targetModelNormal[2] = 0.9367f;
	armIn.tapRateHz = 0.0f; // stationary reach accuracy check first
	armIn.weight = 1.0f;

	df3::anim::ArmIkState armSt{};
	Check( df3::anim::SolveTwoBoneArmIK( md.skeleton, bones, armIn, armSt, 0.016f, true, localPoses, nullptr ),
		   "SolveTwoBoneArmIK succeeds on reachable LCARS target" );

	std::vector<dfo_anim::Mat3x4> solvedWorld;
	dfo_anim::ComputeWorldMatrices( md.skeleton, localPoses, solvedWorld );
	const auto& hm = solvedWorld[static_cast<size_t>( bones.hand[1] )];
	const float err = std::sqrt(
		( hm.m[3] - armIn.targetModelPos[0] ) * ( hm.m[3] - armIn.targetModelPos[0] ) +
		( hm.m[7] - armIn.targetModelPos[1] ) * ( hm.m[7] - armIn.targetModelPos[1] ) +
		( hm.m[11] - armIn.targetModelPos[2] ) * ( hm.m[11] - armIn.targetModelPos[2] ) );
	Check( std::isfinite( err ) && err < 0.75f, "SolveTwoBoneArmIK places hand within 0.75u of LCARS target" );

	// Tap cycle trigger check.
	armIn.tapRateHz = 4.0f;
	bool sawTap = false;
	for ( int i = 0; i < 40; ++i )
	{
		bool fired = false;
		dfo_anim::FillRestPose( md.skeleton, localPoses );
		df3::anim::SolveTwoBoneArmIK( md.skeleton, bones, armIn, armSt, 0.02f, false, localPoses, &fired );
		if ( fired )
			sawTap = true;
	}
	Check( sawTap, "SolveTwoBoneArmIK fires LCARS touch-down tap events" );

	// 2. Full CharacterPoseStack via AnimSystem: Vulcan brow + voice energy + blink-on-saccade.
	df3::anim::AnimSystem sys;
	sys.Reset();
	df3::anim::EntityAnimInput in{};
	in.stateKey = 99;
	in.modelIndex = 1;
	in.actingPose = static_cast<int>( hz_sim::ActingPoseKind::ConsoleWork );
	in.facialProfileFlags = hz_sim::FACIAL_PROFILE_VULCAN_BROW;
	in.facialVoiceEnergy = 0.85f;
	in.hasLookAt = true;
	in.lookAtWorld[0] = 100.0f;
	in.lookAtWorld[1] = -60.0f;
	in.lookAtWorld[2] = 68.0f;
	in.hasHandIk = true;
	in.handIkSide = 1;
	in.handIkWorldPos[0] = 18.0f;
	in.handIkWorldPos[1] = -10.0f;
	in.handIkWorldPos[2] = 56.0f;
	in.lcarsTapRateHz = 2.5f;

	df3::anim::EntityAnimOutput out{};
	for ( int i = 0; i < 20; ++i )
	{
		sys.BeginFrame( 0.02f, ( i + 1 ) * 20000 );
		Check( sys.EvaluateEntity( md, in, out ), "CharacterPoseStack EvaluateEntity succeeds" );
	}
	const float browAsym = std::fabs( out.facialMorphs.browDownL - out.facialMorphs.browDownR );
	Check( out.facialMorphs.browUp > 0.25f && browAsym > 0.12f,
		   "Vulcan profile drives asymmetric raised/lowered brows" );
	Check( out.facialMorphs.jawWide > 0.10f, "Voice energy drives subtle jaw openness" );

	// Verify ApplyFacialStateToMorphs emits non-zero Vulcan morphs.
	std::vector<float> morphWeights;
	bool anyNonZero = false;
	df3::anim::ApplyFacialStateToMorphs( md, out.facialMorphs, 0, 0.0f, 0, 0.0f, morphWeights, anyNonZero );
	Check( anyNonZero && morphWeights[2] > 0.2f, "ApplyFacialStateToMorphs writes MORPH_BROWS-UP" );

	// Sudden large gaze shift (> 22 deg) triggers blink-on-saccade!
	in.lookAtWorld[0] = 100.0f;
	in.lookAtWorld[1] = 80.0f;
	sys.BeginFrame( 0.02f, 500000 );
	sys.EvaluateEntity( md, in, out );
	Check( out.blinkWeight > 0.15f, "Large gaze shift triggers blink-on-saccade" );
}

} // namespace

int main()
{
	TestActorActingManagerAndVulcanInference();
	TestTwoBoneArmIkAndCharacterPoseStack();
	if ( gFails > 0 )
	{
		std::fprintf( stderr, "act01_acting_ik_test: %d failures\n", gFails );
		return 1;
	}
	std::printf( "act01_acting_ik_test: PASS\n" );
	return 0;
}
