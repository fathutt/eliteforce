/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for EF1 ICARUS v1.57 .ibi -> Morpheus .scr transpiler and
// EF1 -> EF2 entity/NPC mapper (EF1-01 / EF1-02).

#include "tools/migrate/bsp_level.h"
#include "tools/migrate/ef1_entity_map.h"
#include "tools/migrate/ef1_icarus.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{

int gChecks = 0;
int gFailures = 0;

#define CHECK(cond)                                                               \
	do {                                                                          \
		++gChecks;                                                                \
		if (!(cond)) {                                                            \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
			++gFailures;                                                          \
		}                                                                         \
	} while (0)

void PushU32(std::vector<uint8_t>& buf, uint32_t v)
{
	buf.push_back((uint8_t)(v & 0xFFu));
	buf.push_back((uint8_t)((v >> 8) & 0xFFu));
	buf.push_back((uint8_t)((v >> 16) & 0xFFu));
	buf.push_back((uint8_t)((v >> 24) & 0xFFu));
}

void PushF32(std::vector<uint8_t>& buf, float f)
{
	uint32_t u = 0;
	std::memcpy(&u, &f, sizeof(u));
	PushU32(buf, u);
}

void PushStrMember(std::vector<uint8_t>& buf, const std::string& s)
{
	PushU32(buf, 4); // TK_STRING
	PushU32(buf, (uint32_t)(s.size() + 1));
	buf.insert(buf.end(), s.begin(), s.end());
	buf.push_back(0);
}

void PushFloatMember(std::vector<uint8_t>& buf, float f)
{
	PushU32(buf, 6); // TK_FLOAT
	PushU32(buf, 4);
	PushF32(buf, f);
}

void TestIcarusDecodeAndTranspile()
{
	std::vector<uint8_t> ibi;
	ibi.insert(ibi.end(), { 'I', 'B', 'I', 0 });
	PushF32(ibi, 1.57f);

	// AFFECT "catwalkborg" 56
	PushU32(ibi, 19);
	PushU32(ibi, 2);
	ibi.push_back(0);
	PushStrMember(ibi, "catwalkborg");
	PushFloatMember(ibi, 56.0f);

	// WAIT 1500.0
	PushU32(ibi, 23);
	PushU32(ibi, 1);
	ibi.push_back(0);
	PushFloatMember(ibi, 1500.0f);

	// SOUND "sound/borg/alert.mp3"
	PushU32(ibi, 20);
	PushU32(ibi, 1);
	ibi.push_back(0);
	PushStrMember(ibi, "sound/borg/alert.mp3");

	// USE "door_bridge"
	PushU32(ibi, 30);
	PushU32(ibi, 1);
	ibi.push_back(0);
	PushStrMember(ibi, "door_bridge");

	// SIGNAL "borg_done"
	PushU32(ibi, 46);
	PushU32(ibi, 1);
	ibi.push_back(0);
	PushStrMember(ibi, "borg_done");

	// SET "SET_ANIM_BOTH" "BOTH_STAND2"
	PushU32(ibi, 26);
	PushU32(ibi, 2);
	ibi.push_back(0);
	PushStrMember(ibi, "SET_ANIM_BOTH");
	PushStrMember(ibi, "BOTH_STAND2");

	// REMOVE "self" (must target $catwalkborg, never $player)
	PushU32(ibi, 34);
	PushU32(ibi, 1);
	ibi.push_back(0);
	PushStrMember(ibi, "self");

	// CAMERA 62 (ENABLE) and 63 (DISABLE)
	PushU32(ibi, 35);
	PushU32(ibi, 1);
	ibi.push_back(0);
	PushFloatMember(ibi, 62.0f);

	PushU32(ibi, 35);
	PushU32(ibi, 1);
	ibi.push_back(0);
	PushFloatMember(ibi, 63.0f);

	// BLOCK_END
	PushU32(ibi, 25);
	PushU32(ibi, 0);
	ibi.push_back(0);

	df3migrate::IcarusScript sc;
	std::string err;
	CHECK(df3migrate::DecodeEf1Ibi(ibi.data(), ibi.size(), sc, err));
	CHECK(err.empty());
	CHECK(sc.blocks.size() == 10);

	const std::string scr = df3migrate::TranspileIcarusToMorpheus("real_scripts/borg1/intro.ibi", sc);
	CHECK(scr.find("void ef1_borg1_intro()") != std::string::npos);
	CHECK(scr.find("doesEntityExist( $catwalkborg )") != std::string::npos);
	CHECK(scr.find("wait( 1.500 );") != std::string::npos);
	CHECK(scr.find("playsound( \"sound/borg/alert.mp3\", 0, 1, 512 )") != std::string::npos);
	CHECK(scr.find("trigger( \"$door_bridge\" );") != std::string::npos);
	CHECK(scr.find("$world.setFloatVar( \"ef1_sig_borg_done\", 1 );") != std::string::npos);
	CHECK(scr.find("$catwalkborg.anim( \"idle\" );") != std::string::npos);
	CHECK(scr.find("$catwalkborg.remove();") != std::string::npos);
	CHECK(scr.find("$player.remove()") == std::string::npos);
	CHECK(scr.find("cinematic();") != std::string::npos);
	CHECK(scr.find("noncinematic();") != std::string::npos);

	// Braces must be balanced.
	int depth = 0;
	for (char c : scr)
	{
		if (c == '{') ++depth;
		else if (c == '}') --depth;
	}
	CHECK(depth == 0);
}

void TestEf1EntityMapper()
{
	const std::string raw =
		"{\n"
		"\"classname\" \"worldspawn\"\n"
		"\"music\" \"music/borg1.mp3\"\n"
		"\"spawnscript\" \"borg1/intro\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"info_player_start\"\n"
		"\"origin\" \"0 0 32\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"npc_borg\"\n"
		"\"script_targetname\" \"CatwalkBorg\"\n"
		"\"origin\" \"128 0 32\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"npc_species8472\"\n"
		"\"NPC_targetname\" \"AlienBoss\"\n"
		"\"soundSet\" \"borg_amb\"\n"
		"\"origin\" \"256 0 32\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"func_breakable\"\n"
		"\"model\" \"*3\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"target_level_change\"\n"
		"\"mapname\" \"borg2\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"target_scriptrunner\"\n"
		"\"usescript\" \"borg1/dooropen\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"func_door\"\n"
		"\"model\" \"*1\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"trigger_hurt\"\n"
		"\"model\" \"*2\"\n"
		"\"spawnflags\" \"13\"\n"
		"\"dmg\" \"500\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"misc_model_breakable\"\n"
		"\"model\" \"models/mapobjects/tour_mode/chair.md3\"\n"
		"\"origin\" \"64 64 0\"\n"
		"}\n";

	const auto res = df3migrate::MapEf1EntitiesToEf2(raw, "borg1");
	CHECK(res.worldSpawnScript == "borg1/intro");
	CHECK(res.worldMusic == "music/borg1.mp3");
	CHECK(res.mappedNpcs == 2);
	CHECK(res.mappedTriggers == 3);
	CHECK(res.mappedDoors == 1);
	CHECK(res.mappedEntities.find("\"soundtrack\" \"music/ef1_borg1.dfscript\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"classname\" \"trigger_changelevel\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"map\" \"borg2\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"thread\" \"ef1_borg1_dooropen\"") != std::string::npos);
	CHECK(res.mappedEntities.find("models/char/borg-sphere-drone-m1.tik") != std::string::npos);
	CHECK(res.mappedEntities.find("models/ef1_char/species8472.tik") != std::string::npos);
	CHECK(res.mappedEntities.find("models/mapobjects/tour_mode/chair.md3") != std::string::npos);
	CHECK(res.mappedEntities.find("ai/ef1_species8472.dfscript") != std::string::npos);
	CHECK(res.mappedEntities.find("\"spawnflags\" \"13\"") == std::string::npos);
	CHECK(res.mappedEntities.find("\"damage\" \"500\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"origin\" \"0 0 8\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"origin\" \"128 0 8\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"origin\" \"256 0 8\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"scale\" \"0.68\"") == std::string::npos);
	CHECK(res.mappedEntities.find("\"scale\" \"1.45\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"targetname\" \"alienboss\"") != std::string::npos);
	CHECK(res.mappedEntities.find("\"soundSet\"") == std::string::npos);
	CHECK(res.mappedEntities.find("\"classname\" \"func_explodingwall\"") != std::string::npos);
}

void TestScaleLevelSource()
{
	auto nearF = [](float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; };

	df3convert::LevelSource src;
	src.info.boundsMin[0] = -100.0f; src.info.boundsMin[1] = -100.0f; src.info.boundsMin[2] = 0.0f;
	src.info.boundsMax[0] = 100.0f;  src.info.boundsMax[1] = 100.0f;  src.info.boundsMax[2] = 128.0f;
	src.info.distanceCull = 1000.0f;

	df3convert::ModelBrushRange md;
	md.mins[0] = -10.0f; md.mins[1] = -20.0f; md.mins[2] = 0.0f;
	md.maxs[0] = 10.0f;  md.maxs[1] = 20.0f;  md.maxs[2] = 80.0f;
	src.models.push_back(md);

	dfw::AreaCell cell;
	cell.mins[0] = 0.0f; cell.mins[1] = 0.0f; cell.mins[2] = 0.0f;
	cell.maxs[0] = 100.0f; cell.maxs[1] = 100.0f; cell.maxs[2] = 100.0f;
	src.areaCells.push_back(cell);

	dfw::FogVolume fog;
	fog.mins[0] = 10.0f; fog.mins[1] = 0.0f; fog.mins[2] = 0.0f;
	fog.maxs[0] = 50.0f; fog.maxs[1] = 50.0f; fog.maxs[2] = 40.0f;
	fog.hasSurface = true;
	fog.surfacePlane[2] = 1.0f;
	fog.surfacePlane[3] = 40.0f;
	fog.depthForOpaque = 200.0f;
	src.fogs.push_back(fog);

	dfw::Flare flare;
	flare.origin[0] = 10.0f; flare.origin[1] = -20.0f; flare.origin[2] = 30.0f;
	src.flares.push_back(flare);

	df3convert::SceneMesh mesh;
	mesh.positions = { 10.0f, 20.0f, 30.0f };
	mesh.normals = { 0.0f, 0.0f, 1.0f };
	src.meshes.push_back(mesh);

	df3convert::AuthoredColMesh cm;
	cm.vertices = { -10.0f, 0.0f, 64.0f };
	src.extraColMeshes.push_back(cm);

	dfw::ColPlane pl;
	pl.normal[0] = 0.0f; pl.normal[1] = 0.0f; pl.normal[2] = 1.0f;
	pl.dist = 100.0f;
	src.planes.push_back(pl);

	dfw::ColBrush br;
	br.mins[0] = -10.0f; br.mins[1] = -10.0f; br.mins[2] = 0.0f;
	br.maxs[0] = 10.0f;  br.maxs[1] = 10.0f;  br.maxs[2] = 100.0f;
	src.brushes.push_back(br);

	dfw::Light ptLight;
	ptLight.type = dfw::LightType::Point;
	ptLight.position[0] = 100.0f; ptLight.position[1] = 0.0f; ptLight.position[2] = 64.0f;
	ptLight.range = 200.0f;
	ptLight.intensity = 10.0f;
	src.lights.push_back(ptLight);

	dfw::Light sunLight;
	sunLight.type = dfw::LightType::Directional;
	sunLight.intensity = 5.0f;
	src.lights.push_back(sunLight);

	src.entities =
		"{\n"
		"\"classname\" \"worldspawn\"\n"
		"\"distancecull\" \"1000\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"info_player_start\"\n"
		"\"origin\" \"100 0 8\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"func_door\"\n"
		"\"model\" \"*1\"\n"
		"\"speed\" \"100\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"func_door\"\n"
		"\"model\" \"*2\"\n"
		"\"lip\" \"8\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"func_plat\"\n"
		"\"model\" \"*3\"\n"
		"\"height\" \"100\"\n"
		"\"speed\" \"200\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"func_rotating\"\n"
		"\"model\" \"*4\"\n"
		"\"speed\" \"90\"\n"
		"}\n";

	CHECK(df3migrate::ScaleLevelSource(src, df3migrate::kEf1ToEf2Scale));
	CHECK(nearF(src.info.boundsMax[2], 128.0f * 1.45f));
	CHECK(nearF(src.info.distanceCull, 1450.0f));
	CHECK(nearF(src.models[0].maxs[2], 80.0f * 1.45f));
	CHECK(nearF(src.areaCells[0].maxs[0], 145.0f));
	CHECK(nearF(src.fogs[0].surfacePlane[3], 40.0f * 1.45f));
	CHECK(nearF(src.fogs[0].depthForOpaque, 290.0f));
	CHECK(nearF(src.flares[0].origin[2], 30.0f * 1.45f));
	CHECK(nearF(src.meshes[0].positions[0], 14.5f));
	CHECK(nearF(src.meshes[0].normals[2], 1.0f));
	CHECK(nearF(src.extraColMeshes[0].vertices[2], 64.0f * 1.45f));
	CHECK(nearF(src.planes[0].dist, 145.0f));
	CHECK(nearF(src.planes[0].normal[2], 1.0f));
	CHECK(nearF(src.brushes[0].maxs[2], 145.0f));
	CHECK(nearF(src.lights[0].position[0], 145.0f));
	CHECK(nearF(src.lights[0].range, 290.0f));
	CHECK(nearF(src.lights[0].intensity, 10.0f * 1.45f * 1.45f));
	CHECK(nearF(src.lights[1].intensity, 5.0f));
	CHECK(src.entities.find("\"distancecull\" \"1450\"") != std::string::npos);
	CHECK(src.entities.find("\"origin\" \"145 0 11.6\"") != std::string::npos);
	CHECK(src.entities.find("\"lip\" \"12\"") != std::string::npos);
	CHECK(src.entities.find("\"lip\" \"11.6\"") != std::string::npos);
	CHECK(src.entities.find("\"height\" \"145\"") != std::string::npos);
	CHECK(src.entities.find("\"speed\" \"145\"") != std::string::npos);
	CHECK(src.entities.find("\"speed\" \"290\"") != std::string::npos);
	CHECK(src.entities.find("\"speed\" \"90\"") != std::string::npos);
}

} // namespace

int main()
{
	TestIcarusDecodeAndTranspile();
	TestEf1EntityMapper();
	TestScaleLevelSource();
	if (gFailures)
	{
		std::fprintf(stderr, "ef1_icarus_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("ef1_icarus_test: %d checks passed\n", gChecks);
	return 0;
}
