/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for MAP-01 dfmap binary format and offline floorplan generation.

#include "src/asset/dfmap.h"
#include "src/asset/dfw.h"
#include "tools/convert/floorplan_build.h"
#include "tools/convert/nav_build.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static int g_failures = 0;

#define CHECK( cond, msg ) \
	do { \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL: %s (line %d)\n", msg, __LINE__ ); \
			++g_failures; \
		} \
	} while ( 0 )

static dfw::ColMesh MakeFlatFloorQuad( float x0, float y0, float x1, float y1, float z )
{
	dfw::ColMesh m;
	m.contentFlags = 1u; // CONTENTS_SOLID
	m.surfaceFlags = 0u;
	m.mins[0] = x0; m.mins[1] = y0; m.mins[2] = z - 8.0f;
	m.maxs[0] = x1; m.maxs[1] = y1; m.maxs[2] = z;
	m.vertices = {
		x0, y0, z,
		x1, y0, z,
		x1, y1, z,
		x0, y1, z,
	};
	// Q3/DFW CW winding from above (+Z outward normal).
	m.indices = { 0, 3, 2, 0, 2, 1 };
	return m;
}

int main()
{
	// Build a two-story synthetic dfw::World (floor 0 at z=0, floor 1 at z=240).
	dfw::World world;
	world.info.boundsMin[0] = -256.0f; world.info.boundsMin[1] = -256.0f; world.info.boundsMin[2] = -32.0f;
	world.info.boundsMax[0] =  256.0f; world.info.boundsMax[1] =  256.0f; world.info.boundsMax[2] = 320.0f;

	world.collision.meshes.push_back( MakeFlatFloorQuad( -128.0f, -128.0f, 128.0f, 128.0f, 0.0f ) );
	world.collision.meshes.push_back( MakeFlatFloorQuad( -128.0f, -128.0f, 128.0f, 128.0f, 240.0f ) );

	dfw::Model worldModel;
	worldModel.firstColMesh = 0;
	worldModel.colMeshCount = (uint32_t)world.collision.meshes.size();
	world.models.push_back( worldModel );

	// Two PVS area cells: cluster 1 on lower floor, cluster 2 on upper floor.
	dfw::AreaCell c0;
	c0.mins[0] = -200.0f; c0.mins[1] = -200.0f; c0.mins[2] = -32.0f;
	c0.maxs[0] =  200.0f; c0.maxs[1] =  200.0f; c0.maxs[2] = 120.0f;
	c0.area = 0; c0.cluster = 1;
	dfw::AreaCell c1;
	c1.mins[0] = -200.0f; c1.mins[1] = -200.0f; c1.mins[2] = 160.0f;
	c1.maxs[0] =  200.0f; c1.maxs[1] =  200.0f; c1.maxs[2] = 320.0f;
	c1.area = 0; c1.cluster = 2;
	world.areas.cells.push_back( c0 );
	world.areas.cells.push_back( c1 );

	// Add start + exit markers.
	dfw::Entity startEnt;
	startEnt.classname = "info_player_start";
	dfw::EntityProp sp;
	sp.key = "origin"; sp.type = dfw::EntityPropType::Vec3;
	sp.vecVal[0] = 0.0f; sp.vecVal[1] = 0.0f; sp.vecVal[2] = 16.0f;
	startEnt.props.push_back( sp );
	world.entityList.push_back( startEnt );

	dfw::Entity exitEnt;
	exitEnt.classname = "target_level_change";
	dfw::EntityProp ep;
	ep.key = "origin"; ep.type = dfw::EntityPropType::Vec3;
	ep.vecVal[0] = 64.0f; ep.vecVal[1] = 64.0f; ep.vecVal[2] = 256.0f;
	dfw::EntityProp mp;
	mp.key = "mapname"; mp.type = dfw::EntityPropType::String; mp.strVal = "next_level";
	exitEnt.props.push_back( ep );
	exitEnt.props.push_back( mp );
	world.entityList.push_back( exitEnt );

	// 1. Test ColMesh fallback path (navMesh == nullptr).
	dfmap::Floorplan colPlan;
	df3convert::FloorplanBuildStats colStats;
	std::string err;
	CHECK( df3convert::BuildFloorplanFromWorld( world, nullptr, {}, colPlan, &colStats, err ),
		"ColMesh fallback floorplan build succeeds" );
	CHECK( !colStats.usedNavMesh, "used ColMesh fallback" );
	CHECK( colPlan.floors.size() == 2, "separated into 2 floors" );
	CHECK( colPlan.tris.size() == 4, "4 triangles (2 per floor)" );
	CHECK( colPlan.edges.size() == 8, "8 boundary edges (4 per quad)" );
	CHECK( colPlan.markers.size() == 2, "extracted start and exit markers" );
	CHECK( colPlan.markers[0].kind == dfmap::MarkerKind::Start && colPlan.markers[0].floorIdx == 0 && colPlan.markers[0].cluster == 1,
		"start marker on floor 0 cluster 1" );
	CHECK( colPlan.markers[1].kind == dfmap::MarkerKind::Exit && colPlan.markers[1].floorIdx == 1 && colPlan.markers[1].cluster == 2,
		"exit marker on floor 1 cluster 2" );
	CHECK( std::strcmp( colPlan.markers[1].label, "next_level" ) == 0, "exit marker uses mapname" );
	CHECK( dfmap::FloorForZ( colPlan, 10.0f ) == 0, "z=10 maps to floor 0" );
	CHECK( dfmap::FloorForZ( colPlan, 245.0f ) == 1, "z=245 maps to floor 1" );

	// 2. Test NAV-01 Detour navmesh path.
	dtNavMesh navMesh;
	df3convert::NavBuildOptions navOpt;
	df3convert::NavBuildStats navStats;
	CHECK( df3convert::BuildNavMeshFromWorld( world, navOpt, navMesh, &navStats, err ),
		"navmesh build on synthetic world succeeds" );
	dfmap::Floorplan navPlan;
	df3convert::FloorplanBuildStats navFpStats;
	CHECK( df3convert::BuildFloorplanFromWorld( world, &navMesh, {}, navPlan, &navFpStats, err ),
		"navmesh floorplan build succeeds" );
	CHECK( navFpStats.usedNavMesh, "used navmesh primary source" );
	CHECK( navPlan.floors.size() == 2, "navmesh floorplan has 2 floors" );
	CHECK( !navPlan.tris.empty() && !navPlan.edges.empty(), "navmesh floorplan emitted tris and wall edges" );

	// 3. Test dfmap v2 binary serialization round-trip + CRC corruption rejection + v1 backward compatibility.
	CHECK( dfmap::kVersion == 2u, "default dfmap format version is v2" );
	CHECK( df3convert::FloorplanBuildOptions{}.maxFloors == 32u, "default maxFloors raised to 32 for multi-deck hubs" );
	CHECK( !navPlan.verts.empty() && std::fabs( navPlan.verts.back().z - 240.0f ) < 250.0f,
		"v2 vertices store 3D Z coordinates" );

	// Add an exterior silhouette edge and verify v2 flag preservation.
	if ( navPlan.verts.size() >= 2 )
	{
		dfmap::Edge silEdge;
		silEdge.v0 = 0;
		silEdge.v1 = 1;
		silEdge.floorIdx = -1;
		silEdge.flags = dfmap::kEdgeFlagExteriorSilhouette;
		silEdge.cluster = -1;
		navPlan.edges.push_back( silEdge );
	}

	std::vector<uint8_t> bytes;
	CHECK( dfmap::Write( navPlan, bytes, err ), "dfmap::Write v2 succeeds" );
	dfmap::Floorplan decoded;
	CHECK( dfmap::Read( bytes.data(), bytes.size(), decoded, err ), "dfmap::Read v2 round-trip succeeds" );
	CHECK( decoded.floors.size() == navPlan.floors.size(), "floors count preserved" );
	CHECK( decoded.verts.size() == navPlan.verts.size(), "verts count preserved" );
	CHECK( decoded.tris.size() == navPlan.tris.size(), "tris count preserved" );
	CHECK( decoded.edges.size() == navPlan.edges.size(), "edges count preserved" );
	CHECK( decoded.markers.size() == navPlan.markers.size(), "markers count preserved" );
	CHECK( !decoded.edges.empty() && ( decoded.edges.back().flags & dfmap::kEdgeFlagExteriorSilhouette ) != 0,
		"v2 silhouette edge flag preserved" );

	// Verify v1 backward compatibility.
	std::vector<uint8_t> v1Bytes;
	CHECK( dfmap::Write( colPlan, v1Bytes, err, dfmap::kVersionV1 ), "dfmap::Write v1 succeeds" );
	dfmap::Floorplan v1Decoded;
	CHECK( dfmap::Read( v1Bytes.data(), v1Bytes.size(), v1Decoded, err ), "dfmap::Read v1 backward-compat succeeds" );
	CHECK( v1Decoded.verts.size() == colPlan.verts.size() && v1Decoded.edges.size() == colPlan.edges.size(),
		"v1 decoded verts and edges match" );

	// Verify > 12 floors supported with default FloorplanBuildOptions (e.g. 15-deck hub).
	dfw::World multiDeck;
	for ( int d = 0; d < 15; ++d )
		multiDeck.collision.meshes.push_back( MakeFlatFloorQuad( -64.0f, -64.0f, 64.0f, 64.0f, -(float)d * 216.0f ) );
	dfw::Model mdm;
	mdm.firstColMesh = 0;
	mdm.colMeshCount = (uint32_t)multiDeck.collision.meshes.size();
	multiDeck.models.push_back( mdm );
	dfmap::Floorplan mdPlan;
	CHECK( df3convert::BuildFloorplanFromWorld( multiDeck, nullptr, {}, mdPlan, nullptr, err ),
		"15-deck floorplan builds with default maxFloors=32" );
	CHECK( mdPlan.floors.size() == 15u, "all 15 floors preserved without merging" );

	// Flip a payload byte and verify CRC rejects it.
	bytes.back() ^= 0x5Au;
	dfmap::Floorplan corrupt;
	CHECK( !dfmap::Read( bytes.data(), bytes.size(), corrupt, err ), "corrupted payload rejected by CRC" );

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "dfmap_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "dfmap_test: all checks passed (nav floors=%zu verts=%zu tris=%zu edges=%zu)\n",
		navPlan.floors.size(), navPlan.verts.size(), navPlan.tris.size(), navPlan.edges.size() );
	return 0;
}
