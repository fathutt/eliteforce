/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/zerog_system.h"
#include "src/game/cgame/cg_camera.h"
#include "src/server/hz_server.h"

#include <cmath>
#include <cstdio>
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

float Dot3( const float a[3], const float b[3] )
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

float Len3( const float a[3] )
{
	return std::sqrt( Dot3( a, a ) );
}

bool AllFinite3( const float a[3] )
{
	return std::isfinite( a[0] ) && std::isfinite( a[1] ) && std::isfinite( a[2] );
}

void TestQuaternionAndMagBasisAllNormals()
{
	const float testNormals[][3] = {
		{  0.0f,  0.0f,  1.0f }, // floor
		{  1.0f,  0.0f,  0.0f }, // +X wall
		{ -1.0f,  0.0f,  0.0f }, // -X wall
		{  0.0f,  1.0f,  0.0f }, // +Y wall
		{  0.0f, -1.0f,  0.0f }, // -Y wall
		{  0.0f,  0.0f, -1.0f }, // 180-deg inverted ceiling
		{  0.70710678f, 0.0f, 0.70710678f }, // 45-deg hull slope
	};

	const float worldUp[3] = { 0.0f, 0.0f, 1.0f };
	const float viewAng[3] = { 12.0f, 35.0f, 0.0f };

	for ( const auto& n : testNormals )
	{
		float q[4]{};
		hz_sim::ZeroGSystem::BuildUpAlignmentQuat( n, q );
		const float qLen = std::sqrt( q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] );
		Check( std::isfinite( qLen ) && std::fabs( qLen - 1.0f ) < 1e-4f, "BuildUpAlignmentQuat unit length" );

		float rotUp[3]{};
		hz_sim::ZeroGSystem::RotateVecByQuat( q, worldUp, rotUp );
		Check( AllFinite3( rotUp ) && Dot3( rotUp, n ) > 0.999f, "BuildUpAlignmentQuat maps +Z onto magNormal" );

		float fwd[3], left[3], up[3];
		hz_sim::ZeroGSystem::ComputeMagBasis( n, viewAng, fwd, left, up );
		Check( AllFinite3( fwd ) && AllFinite3( left ) && AllFinite3( up ), "ComputeMagBasis finite" );
		Check( std::fabs( Len3( fwd ) - 1.0f ) < 1e-3f && std::fabs( Len3( left ) - 1.0f ) < 1e-3f &&
			   std::fabs( Len3( up ) - 1.0f ) < 1e-3f, "ComputeMagBasis unit vectors" );
		Check( std::fabs( Dot3( fwd, left ) ) < 1e-3f, "ComputeMagBasis fwd perpendicular to left" );
		Check( Dot3( up, n ) > 0.999f, "ComputeMagBasis up equals magNormal" );
	}

	// Inverted ceiling eye position extends downward along -Z.
	const float org[3] = { 10.0f, 20.0f, 100.0f };
	const float ceilN[3] = { 0.0f, 0.0f, -1.0f };
	float eye[3]{};
	hz_sim::ZeroGSystem::ComputeMagEyePos( org, ceilN, 12.0f, eye );
	Check( std::fabs( eye[2] - 88.0f ) < 1e-3f, "Ceiling eye offset points along -Z" );

	// ProjectWishOntoPlane zeroes out normal component.
	const float wish[3] = { 100.0f, 50.0f, -75.0f };
	const float wallN[3] = { 1.0f, 0.0f, 0.0f };
	float proj[3]{};
	hz_sim::ZeroGSystem::ProjectWishOntoPlane( wish, wallN, proj );
	Check( std::fabs( proj[0] ) < 1e-4f && std::fabs( proj[1] - 50.0f ) < 1e-4f &&
		   std::fabs( proj[2] + 75.0f ) < 1e-4f, "ProjectWishOntoPlane strips wall-normal component" );
}

void TestZeroGSerializeMagNormalAndCameraSlerp()
{
	auto& zg = hz_sim::ZeroGSystem::Get();
	zg.Reset();
	auto& pst = zg.GetPlayerStateMutable();
	pst.mode = hz_sim::ZeroGMode::MagLock;
	pst.magNormal[0] = 0.0f;
	pst.magNormal[1] = 0.0f;
	pst.magNormal[2] = -1.0f;

	std::vector<uint8_t> blob;
	zg.SerializeState( blob );
	zg.Reset();
	Check( zg.DeserializeState( blob ), "ZeroGSystem DeserializeState succeeds" );
	Check( zg.GetPlayerState().magNormal[2] < -0.99f, "Ceiling magNormal persisted across save/load" );

	// Camera SLERP from floor -> +X wall -> 180-deg ceiling -> back to 1g floor.
	CG_Camera_Init( nullptr );
	hz_sv::PlayerSnapshot ps{};
	ps.valid = true;
	ps.origin[2] = 64.0f;
	ps.viewheight = 12.0f;
	ps.fov = 90.0f;
	ps.zeroGMode = 1;
	ps.magNormal[0] = 0.0f;
	ps.magNormal[1] = 0.0f;
	ps.magNormal[2] = 1.0f;

	CameraFrameOutput out{};
	CG_Camera_EvaluateFrame( ps, 1920, 1080, 0.016f, 16000, out );
	Check( !out.hasViewAxis, "Normal floor magNormal does not force non-vertical viewAxis" );

	// Transition onto 180-deg inverted ceiling over ~1.2 seconds of frames.
	ps.magNormal[0] = 0.0f;
	ps.magNormal[1] = 0.0f;
	ps.magNormal[2] = -1.0f;
	for ( int i = 0; i < 80; ++i )
	{
		CG_Camera_EvaluateFrame( ps, 1920, 1080, 0.016f, 32000 + i * 16000, out );
	}
	Check( out.hasViewAxis, "Inverted ceiling enables full quaternion viewAxis" );
	Check( out.magUp[2] < -0.95f, "Camera magUp SLERPs cleanly to inverted ceiling -Z" );
	Check( std::fabs( Len3( out.viewAxis[0] ) - 1.0f ) < 1e-3f &&
		   std::fabs( Len3( out.viewAxis[1] ) - 1.0f ) < 1e-3f &&
		   std::fabs( Len3( out.viewAxis[2] ) - 1.0f ) < 1e-3f,
		   "Ceiling viewAxis remains orthonormal" );
	Check( out.viewOrg[2] < ps.origin[2], "Ceiling camera eye position lies below hull center" );

	// Exit Zero-G back to 1g floor -> SLERP returns smoothly to +Z up.
	ps.zeroGMode = 0;
	ps.magNormal[2] = 1.0f;
	for ( int i = 0; i < 120; ++i )
	{
		CG_Camera_EvaluateFrame( ps, 1920, 1080, 0.016f, 2000000 + i * 16000, out );
	}
	Check( out.magUp[2] > 0.99f, "Exiting Zero-G SLERPs camera cleanly back to +Z floor up" );
}

} // namespace

int main()
{
	TestQuaternionAndMagBasisAllNormals();
	TestZeroGSerializeMagNormalAndCameraSlerp();
	if ( gFails > 0 )
	{
		std::fprintf( stderr, "zerog02_wallwalk_test: %d failures\n", gFails );
		return 1;
	}
	std::printf( "zerog02_wallwalk_test: PASS\n" );
	return 0;
}
