/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/core/ef_campaign_config.h"
#include "src/game/cgame/cg_camera.h"
#include "src/game/sim/campaign_mechanics.h"
#include "src/render/vulkan/vk_lut.h"
#include "src/server/hz_server.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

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

bool ReadTextFile( const std::string& path, std::string& out )
{
	std::ifstream f( path, std::ios::binary );
	if ( !f )
		return false;
	std::ostringstream ss;
	ss << f.rdbuf();
	out = ss.str();
	return true;
}

void TestCamp01All20Worlds()
{
	const char* kAll20Maps[] = {
		"s01e01_borg_prologue", "s01e02_voyager_boarded", "s01e03_stasis_vessel",
		"s01e04_scavenger_ship", "s01e05_borg_cube", "s01e06_dreadnought",
		"s01e07_cargo_outbreak", "s01e08_the_forge", "s01e09_borg_sphere", "uss_voyager",
		"s02e01_sfa", "s02e02_uss_dallas", "s02e03_attrexian_station",
		"s02e04_drull_ruins1", "s02e05_enterprise_siege", "s02e06_attrexian_colony",
		"s02e07_drull_ruins2", "s02e08_klingon_outpost", "s02e09_romulan_finale", "uss_enterprise_e"
	};

	auto& mgr = hz_sim::CampaignMechanicsManager::Get();
	for ( const char* m : kAll20Maps )
	{
		const auto spec = mgr.ConfigureForMap( m, 42ULL );
		Check( spec.canonicalMap && spec.canonicalMap[0] != '\0', "Canonical map resolved for all 20 worlds" );
	}

	// Spot-check key episodes.
	const auto siege = mgr.ConfigureForMap( "s02e05_enterprise_siege", 99ULL );
	Check( siege.crisisMode == hz_sim::CrisisMode::Siege && siege.enableZeroG && siege.enableSquadRoster,
		   "Enterprise-E Siege enables Siege crisis + ZeroG + Squad" );

	const auto borg = mgr.ConfigureForMap( "s01e09_borg_sphere", 99ULL );
	Check( borg.enableBorgAdaptation && borg.enableZeroG && borg.primaryEnemyFaction == hz_sim::AiFaction::Borg,
		   "Borg Sphere enables Borg adaptation + ZeroG" );

	const auto rom = mgr.ConfigureForMap( "s02e09_romulan_finale", 99ULL );
	Check( rom.enableRomulanCloak && rom.primaryEnemyFaction == hz_sim::AiFaction::Romulan,
		   "Romulan Finale enables Romulan cloak" );

	const auto hub = mgr.ConfigureForMap( "uss_enterprise_e", 99ULL );
	Check( hub.isHub && hub.crisisMode == hz_sim::CrisisMode::Off,
		   "Enterprise-E hub is peaceful CRISIS_EXEMPT" );
	const auto* sec0 = hz_sim::ShipDeckGraph::Get().FindSector( 0 );
	Check( sec0 != nullptr && sec0->crisisExempt, "Hub sector 0 marked CRISIS_EXEMPT" );
}

void TestEnv01ManifestsAndLuts( const std::string& repoRoot )
{
	const char* manifests[2] = { "games/ef1/campaign.dfscript", "games/ef2/campaign.dfscript" };
	int totalEpisodes = 0;
	for ( const char* rel : manifests )
	{
		std::string buf, err;
		Check( ReadTextFile( repoRoot + "/" + rel, buf ), "Read campaign.dfscript" );
		df3::CampaignConfig cfg{};
		Check( df3::LoadCampaignConfigFromBuffer( buf.c_str(), buf.size(), rel, cfg, err ),
			   "Parse campaign.dfscript with ENV-01 atmosphere fields" );
		for ( const auto& ep : cfg.episodes )
		{
			++totalEpisodes;
			Check( !ep.atmosphere.lutName.empty(), "Every episode/hub has an ENV-01 LUT" );
			Check( !ep.atmosphere.airParticlesPreset.empty(), "Every episode/hub has an ENV-01 air_particles preset" );
			if ( ep.isHub )
			{
				Check( ep.atmosphere.skyOrbitalPreset == "warp_cruise" && ep.atmosphere.skyWarpSpeed > 0.5f,
					   "Both ship hubs enable procedural warp_cruise starfield streaks" );
			}
		}
	}
	Check( totalEpisodes == 20, "Verified all 20 episodes & hubs across EF1+EF2" );

	// Verify all 6 generated 3D .cube LUTs parse cleanly if /home/ivan/eliteforce/data exists.
	const char* luts[] = {
		"starfleet_clean", "borg_emerald", "romulan_teal",
		"klingon_amber", "alien_desert", "deep_space_noir"
	};
	for ( const char* name : luts )
	{
		std::string cubeText;
		const std::string path = "/home/ivan/eliteforce/data/shared/luts/" + std::string( name ) + ".cube";
		if ( ReadTextFile( path, cubeText ) )
		{
			df3::lut::Lut3DData parsed{};
			std::string err;
			Check( df3::lut::ParseCubeLut( cubeText, parsed, err ) && parsed.size == 17,
				   "Generated 17x17x17 .cube LUT parses cleanly" );
		}
	}
}

void TestCam03AggressiveTngDirector()
{
	CG_Camera_Init( nullptr );
	hz_sv::PlayerSnapshot ps{};
	ps.valid = true;
	ps.cinematic = true;
	ps.useCamera = true;
	ps.fov = 65.0f;
	ps.cameraOrigin[0] = 120.0f;
	ps.cameraOrigin[1] = 0.0f;
	ps.cameraOrigin[2] = 72.0f;

	const float closeSpeaker[3] = { 200.0f, 0.0f, 0.0f };
	Check( CG_Camera_ShouldOverrideDialogueCam( ps, closeSpeaker ),
		   "CAM-03 overrides close interior retail dialogue .cam" );

	// Wide space flyby (FOV >= 105 deg) must NOT be overridden by dialogue director.
	ps.fov = 120.0f;
	Check( !CG_Camera_ShouldOverrideDialogueCam( ps, closeSpeaker ),
		   "CAM-03 preserves wide-FOV space flyby .cam" );

	// Far space camera (> 460u) must NOT be overridden.
	ps.fov = 70.0f;
	ps.cameraOrigin[0] = 1500.0f;
	Check( !CG_Camera_ShouldOverrideDialogueCam( ps, closeSpeaker ),
		   "CAM-03 preserves distant space establishing .cam" );
}

} // namespace

int main( int argc, char** argv )
{
	const std::string repoRoot = ( argc > 1 && argv[1] ) ? std::string( argv[1] ) : ".";
	TestCamp01All20Worlds();
	TestEnv01ManifestsAndLuts( repoRoot );
	TestCam03AggressiveTngDirector();
	if ( gFails > 0 )
	{
		std::fprintf( stderr, "wave2b_camp_env_cam_test: %d failures\n", gFails );
		return 1;
	}
	std::printf( "wave2b_camp_env_cam_test: PASS\n" );
	return 0;
}
