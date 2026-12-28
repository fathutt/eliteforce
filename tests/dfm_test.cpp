/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "asset/dfm.h"
#include "core/dfm_load.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

int g_failures = 0;

void Check(bool cond, const char* expr, int line)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
		++g_failures;
	}
}

#define EXPECT(expr) Check((expr), #expr, __LINE__)

bool Near(float a, float b, float eps = 1e-4f)
{
	return std::fabs(a - b) <= eps;
}

void TestPathMapping()
{
	EXPECT(df3::dfm::SingularDataPath("textures/yavin/wall") == "texture/yavin/wall");
	EXPECT(df3::dfm::SingularDataPath("TEXTURES\\Yavin\\Wall.TGA") == "texture/yavin/wall.tga");
	EXPECT(df3::dfm::SingularDataPath("models/players/kyle/head") == "model/players/kyle/head");
	EXPECT(df3::dfm::SingularDataPath("effects/saber/blade") == "effect/saber/blade");
	EXPECT(df3::dfm::SingularDataPath("sprites/spark") == "sprite/spark");
	EXPECT(df3::dfm::SingularDataPath("powerups/shield") == "powerup/shield");
	EXPECT(df3::dfm::SingularDataPath("texture/already_singular") == "texture/already_singular");
	EXPECT(df3::dfm::SingularDataPath("gfx/shield") == "gfx/shield");
	// levelshots is intentionally NOT mapped (dropped per owner decision 06.12).
	EXPECT(df3::dfm::SingularDataPath("levelshots/yavin1b") == "levelshots/yavin1b");

	EXPECT(df3::dfm::MaterialPath("textures/yavin/wall.tga") == "texture/yavin/wall.dfm");
	EXPECT(df3::dfm::MaterialPath("gfx/shield") == "gfx/shield.dfm");
	EXPECT(df3::dfm::MaterialPath("/etc/passwd").empty());
	EXPECT(df3::dfm::MaterialPath("textures/../evil").empty());
	EXPECT(df3::dfm::MaterialPath("").empty());
}

void TestHeaderValidation()
{
	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;

	// Valid empty material block after strict 2-line @version 2 header (MAT-05)
	EXPECT(df3::dfm::Parse("@version 2\n@kind dfm\nmaterial {\n}\n", "test.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.isEmpty);
	EXPECT(def.stages.empty());

	// CRLF line endings accepted
	EXPECT(df3::dfm::Parse(
		"@version 2\r\n@kind dfm\r\n# comment\r\nmaterial {\r\n  translucent: yes\r\n}\r\n",
		"test.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.translucent);

	// Legacy @version 1 loudly refused (MAT-05)
	EXPECT(!df3::dfm::Parse("@version 1\n@kind dfm\ntranslucent\n", "test.dfm", def, warnings, err));
	EXPECT(!err.empty());

	// Legacy "dfm 1" loudly refused
	EXPECT(!df3::dfm::Parse("dfm 1\ntranslucent\n", "test.dfm", def, warnings, err));
	EXPECT(!err.empty());

	// Wrong version refused
	EXPECT(!df3::dfm::Parse("@version 3\n@kind dfm\nmaterial {\n}\n", "test.dfm", def, warnings, err));

	// Wrong kind refused
	EXPECT(!df3::dfm::Parse("@version 2\n@kind ref\n", "test.dfm", def, warnings, err));

	// Missing line 2 refused
	EXPECT(!df3::dfm::Parse("@version 2\n", "test.dfm", def, warnings, err));

	// Comment on line 1 refused (header must be strictly lines 1 and 2)
	EXPECT(!df3::dfm::Parse("# comment\n@version 2\n@kind dfm\nmaterial {\n}\n", "test.dfm", def, warnings, err));

	// Unclosed block refused
	EXPECT(!df3::dfm::Parse("@version 2\n@kind dfm\nmaterial {\n  stage0 {\n    map: foo\n}\n", "test.dfm", def, warnings, err));
}

void TestSimplePbrMaterial()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"# Simple single-stage PBR material\n"
		"material {\n"
		"  normal: texture/yavin/stone_n\n"
		"  orm: texture/yavin/stone_orm\n"
		"  normal_scale: (1.0, 1.0, 0.05)\n"
		"  roughness: 0.8\n"
		"}\n";

	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/yavin/stone.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(!def.isEmpty);
	EXPECT(def.stages.empty());
	EXPECT(def.hasTopLevelPbr);
	EXPECT(def.topLevelPbr.normalKind == df3::dfm::NormalMapKind::Normal);
	EXPECT(def.topLevelPbr.normalMap == "texture/yavin/stone_n");
	EXPECT(def.topLevelPbr.physicalKind == df3::dfm::PhysicalMapKind::Orm);
	EXPECT(def.topLevelPbr.physicalMap == "texture/yavin/stone_orm");
	EXPECT(def.topLevelPbr.hasNormalScale && def.topLevelPbr.normalScaleCount == 3);
	EXPECT(Near(def.topLevelPbr.normalScale[0], 1.0f));
	EXPECT(Near(def.topLevelPbr.normalScale[1], 1.0f));
	EXPECT(Near(def.topLevelPbr.normalScale[2], 0.05f));
	EXPECT(def.topLevelPbr.hasRoughness && Near(def.topLevelPbr.roughness, 0.8f));
}

void TestMultiStageAndDf3Keywords()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  surface: sky, nomarks\n"
		"  cull: none\n"
		"  nomip: yes\n"
		"  bake: nolightmap\n"
		"  backdrop_cube: texture/stars\n"
		"  stage0 {\n"
		"    map: texture/kejim/stars_scroll\n"
		"    blend: one zero\n"
		"    normal_height: texture/kejim/stars_nh\n"
		"    rmo: texture/kejim/stars_rmo\n"
		"    rgb: const, (0.25, 0.5, 0.75)\n"
		"    alpha: entity\n"
		"    alphatest: ge128\n"
		"    tcmod: scroll 0.01 0.02, scale 2 2\n"
		"  }\n"
		"}\n";

	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/kejim/stars_scroll.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.surfaceParms.size() == 2 && def.surfaceParms[0] == "sky" && def.surfaceParms[1] == "nomarks");
	EXPECT(def.hasCull && def.cull == df3::dfm::CullMode::None);
	EXPECT(def.noMipMaps);
	EXPECT(def.bakeNoLightmap);
	EXPECT(def.backdropCube == "texture/stars");
	EXPECT(def.stages.size() == 1);
	if (def.stages.size() == 1)
	{
		const auto& st = def.stages[0];
		EXPECT(st.mapKind == df3::dfm::MapKind::Image);
		EXPECT(st.mapName == "texture/kejim/stars_scroll");
		EXPECT(st.hasBlend && st.blendSrc == "GL_ONE" && st.blendDst == "GL_ZERO");
		EXPECT(st.normalKind == df3::dfm::NormalMapKind::NormalHeight);
		EXPECT(st.normalMap == "texture/kejim/stars_nh");
		EXPECT(st.physicalKind == df3::dfm::PhysicalMapKind::Rmo);
		EXPECT(st.physicalMap == "texture/kejim/stars_rmo");
		EXPECT(st.rgbGen == df3::dfm::RgbGen::Const);
		EXPECT(Near(st.rgbConst[0], 0.25f) && Near(st.rgbConst[1], 0.5f) && Near(st.rgbConst[2], 0.75f));
		EXPECT(st.alphaGen == df3::dfm::AlphaGen::Entity);
		EXPECT(st.alphaTest == df3::dfm::AlphaTest::Ge128);
		EXPECT(st.tcMods.size() == 2 && st.tcMods[0] == "scroll 0.01 0.02" && st.tcMods[1] == "scale 2 2");
	}
}

void TestStagelessSkyPreservesZeroStages()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  surface: sky, noimpact\n"
		"  notc: yes\n"
		"  bake: nolightmap\n"
		"  sky: textures/skies/yavin 512 -\n"
		"}\n";

	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/skies/yavin.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.stages.empty());
	EXPECT(def.hasSky);
	EXPECT(def.skyOuter == "textures/skies/yavin");
	EXPECT(Near(def.skyCloudHeight, 512.0f));
	EXPECT(def.skyInner == "-");
}

void TestForwardCompatibilityWarnings()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  translucent: yes\n"
		"  rate: 12\n"
		"  sparkly_future_keyword: 42\n"
		"}\n";

	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/test.dfm", def, warnings, err));
	EXPECT(def.translucent);
	EXPECT(warnings.size() == 1);
	EXPECT(!warnings.empty() && warnings[0].find("sparkly_future_keyword") != std::string::npos);
}

void TestTypedLiquidParamsDirectFromDfm()
{
	// Verify all 5 presets differ meaningfully.
	const auto water = df3::dfm::DefaultLiquidParams(df3::dfm::LiquidKind::Water);
	const auto swamp = df3::dfm::DefaultLiquidParams(df3::dfm::LiquidKind::Swamp);
	const auto slime = df3::dfm::DefaultLiquidParams(df3::dfm::LiquidKind::Slime);
	const auto lava  = df3::dfm::DefaultLiquidParams(df3::dfm::LiquidKind::Lava);
	const auto fall  = df3::dfm::DefaultLiquidParams(df3::dfm::LiquidKind::Fall);
	EXPECT(water.clarity > swamp.clarity);
	EXPECT(swamp.clarity > slime.clarity);
	EXPECT(lava.emissive[0] > 1.0f && lava.refract == 0.0f && lava.foam == 0.0f);
	EXPECT(slime.emissive[1] > slime.emissive[0] && slime.emissive[1] < 1.0f);
	EXPECT(fall.foam == 0.0f && fall.edgeFade == 0.0f);

	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  liquid: swamp\n"
		"  liquid_clarity: 48\n"
		"  liquid_wave_scale: 96\n"
		"  liquid_wave_speed: 0.6\n"
		"  liquid_deep_color: (0.04, 0.07, 0.02)\n"
		"  liquid_emissive: (0.0, 0.25, 0.05)\n"
		"  liquid_emissive_contrast: 0.4\n"
		"  stage0 {\n"
		"    map: texture/yavin/swamp.png\n"
		"  }\n"
		"}\n";

	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/yavin/swamp.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.hasLiquid);
	EXPECT(def.liquid.kind == df3::dfm::LiquidKind::Swamp);
	EXPECT(def.liquid.kindExplicit);
	EXPECT(def.liquid.hasOverrides);
	EXPECT(Near(def.liquid.clarity, 48.0f));
	EXPECT(Near(def.liquid.waveScale, 96.0f));
	EXPECT(def.liquid.deepColor[1] > def.liquid.deepColor[0]);
	EXPECT(def.liquid.emissive[1] > 0.2f);
	EXPECT(def.liquid.emissiveContrast > 0.35f);
	EXPECT(def.stages.size() == 1 && def.stages[0].mapName == "texture/yavin/swamp.png");
}

void TestTypedGlassDirectFromDfm()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  glass: yes\n"
		"  glass_ior: 1.52\n"
		"  glass_thickness: 2.5\n"
		"  glass_roughness: 0.05\n"
		"  glass_fresnel: 1.1\n"
		"  glass_opacity: 0.14\n"
		"  glass_tint: (0.88, 0.96, 1.00)\n"
		"  glass_specular: 1.2\n"
		"  normal: texture/coruscant_v2/glass_window_n\n"
		"}\n";

	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/coruscant_v2/glass_window.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.hasGlass);
	EXPECT(Near(def.glass.ior, 1.52f));
	EXPECT(Near(def.glass.thickness, 2.5f));
	EXPECT(Near(def.glass.roughness, 0.05f));
	EXPECT(Near(def.glass.fresnel, 1.1f));
	EXPECT(Near(def.glass.opacity, 0.14f));
	EXPECT(Near(def.glass.specular, 1.2f));
	EXPECT(def.glass.tint[2] > def.glass.tint[0]);
	EXPECT(def.topLevelPbr.normalMap == "texture/coruscant_v2/glass_window_n");
}

void TestTypedSssDirectFromDfm()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  normal: texture/char/kyle_face_n\n"
		"  orm: texture/char/kyle_face_orm\n"
		"  sss: skin\n"
		"  sss_color: (0.85, 0.25, 0.15)\n"
		"}\n";

	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "model/players/kyle/face.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.hasSss);
	EXPECT(def.sss.strength > 0.4f && def.sss.strength < 0.5f);
	EXPECT(def.sss.color[0] > def.sss.color[1] && def.sss.color[1] > def.sss.color[2]);
	EXPECT(def.topLevelPbr.normalMap == "texture/char/kyle_face_n");
	EXPECT(def.topLevelPbr.physicalMap == "texture/char/kyle_face_orm");
}

void TestMacroVariationDirectFromDfm()
{
	const char* srcScalar =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  albedo: texture/yavin/stone\n"
		"  orm: texture/yavin/stone_orm\n"
		"  macro_variation: 0.65\n"
		"}\n";
	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(srcScalar, "texture/yavin/stone.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.hasMacroVariation);
	EXPECT(Near(def.macroVariation.strength, 0.65f));
	EXPECT(Near(def.macroVariation.scaleMeters, 14.0f));

	const char* srcTuple =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  albedo: texture/imperial/panel\n"
		"  orm: texture/imperial/panel_orm\n"
		"  macro_variation: (0.8, 16.0)\n"
		"}\n";
	df3::dfm::MaterialDef def2;
	warnings.clear();
	EXPECT(df3::dfm::Parse(srcTuple, "texture/imperial/panel.dfm", def2, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def2.hasMacroVariation);
	EXPECT(Near(def2.macroVariation.strength, 0.8f));
	EXPECT(Near(def2.macroVariation.scaleMeters, 16.0f));
}

void TestIncludeAndExtendBase()
{
	std::unordered_map<std::string, std::string> vfs;
	vfs["base/stone.dfm"] =
		"@version 2\n"
		"@kind dfm\n"
		"%stone_base {\n"
		"  surface: stone, solid\n"
		"  normal: texture/yavin/stone_n\n"
		"  orm: texture/yavin/stone_orm\n"
		"  roughness: 0.85\n"
		"}\n";

	dfscript::ReadFn readFn = [&](const std::string& p, std::string& outText, std::string& readErr) -> bool {
		auto it = vfs.find(p);
		if (it == vfs.end())
		{
			readErr = "not found: " + p;
			return false;
		}
		outText = it->second;
		return true;
	};

	const char* childSrc =
		"@version 2\n"
		"@kind dfm\n"
		"@include base/stone.dfm\n"
		"material {\n"
		"  @extend %stone_base\n"
		"  roughness: 0.35\n"
		"}\n";

	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Load(childSrc, "texture/yavin/wet_stone.dfm", readFn, def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.surfaceParms.size() == 2 && def.surfaceParms[0] == "stone");
	EXPECT(def.topLevelPbr.normalMap == "texture/yavin/stone_n");
	EXPECT(def.topLevelPbr.physicalMap == "texture/yavin/stone_orm");
	// Child overrides base roughness
	EXPECT(def.topLevelPbr.hasRoughness && Near(def.topLevelPbr.roughness, 0.35f));

	// Cycle in @extend is loudly refused
	const char* cycleSrc =
		"@version 2\n"
		"@kind dfm\n"
		"%a {\n"
		"  @extend %b\n"
		"}\n"
		"%b {\n"
		"  @extend %a\n"
		"}\n"
		"material {\n"
		"  @extend %a\n"
		"}\n";
	EXPECT(!df3::dfm::Load(cycleSrc, "cycle.dfm", readFn, def, warnings, err));
	EXPECT(!err.empty());

	// Unknown %base in @extend is loudly refused
	const char* missingSrc =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  @extend %does_not_exist\n"
		"}\n";
	EXPECT(!df3::dfm::Load(missingSrc, "missing.dfm", readFn, def, warnings, err));
	EXPECT(!err.empty());
}

void TestDotAlphaGenRanges()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  stage0 {\n"
		"    map: textures/shaderfx/forcefieldblue\n"
		"    blend: src_alpha one\n"
		"    alpha: oneminusdot 0.25 1.0\n"
		"  }\n"
		"  stage1 {\n"
		"    map: textures/shaderfx/forcefieldblue02\n"
		"    blend: src_alpha one\n"
		"    alpha: dot 1.0 0.25\n"
		"  }\n"
		"  stage2 {\n"
		"    map: textures/lights/volume_green_dark\n"
		"    blend: src_alpha one\n"
		"    alpha: dot\n"
		"  }\n"
		"}\n";
	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/borg/ffblue.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.stages.size() == 3);
	EXPECT(def.stages[0].alphaGen == df3::dfm::AlphaGen::OneMinusDot);
	EXPECT(Near(def.stages[0].alphaMin, 0.25f) && Near(def.stages[0].alphaMax, 1.0f));
	EXPECT(def.stages[1].alphaGen == df3::dfm::AlphaGen::Dot);
	EXPECT(Near(def.stages[1].alphaMin, 1.0f) && Near(def.stages[1].alphaMax, 0.25f));
	EXPECT(def.stages[2].alphaGen == df3::dfm::AlphaGen::Dot);
	EXPECT(Near(def.stages[2].alphaMin, 0.0f) && Near(def.stages[2].alphaMax, 1.0f));
}

void TestTypedEnergyDirectFromDfm()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  energy: forcefield\n"
		"  energy_color: (0.16, 0.95, 0.34)\n"
		"  energy_accent: (0.75, 1.00, 0.80)\n"
		"  energy_scale: 14.0\n"
		"  energy_speed: 1.5\n"
		"  energy_fresnel: 2.6\n"
		"  energy_intensity: 2.8\n"
		"  energy_edge: 24.0\n"
		"  energy_distortion: 1.3\n"
		"  energy_opacity: 0.28\n"
		"}\n";
	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/borg/ffgreen.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.hasEnergy);
	EXPECT(def.translucent);
	EXPECT(def.bakeNoLightmap);
	EXPECT(def.energy.kind == df3::dfm::EnergyKind::Forcefield);
	EXPECT(Near(def.energy.color[1], 0.95f) && Near(def.energy.accent[0], 0.75f));
	EXPECT(Near(def.energy.scale, 14.0f) && Near(def.energy.speed, 1.5f));
	EXPECT(Near(def.energy.fresnel, 2.6f) && Near(def.energy.intensity, 2.8f));
	EXPECT(Near(def.energy.edgeFade, 24.0f) && Near(def.energy.distortion, 1.3f));
	EXPECT(Near(def.energy.opacity, 0.28f));

	df3::dfm::MaterialDef tp;
	EXPECT(df3::dfm::Parse("@version 2\n@kind dfm\nmaterial {\n  energy: transporter\n}\n",
		"transport.dfm", tp, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(tp.hasEnergy && tp.energy.kind == df3::dfm::EnergyKind::Transporter);
	EXPECT(Near(tp.energy.intensity, 3.2f));
}

void TestTopLevelAlphaTestPbr()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  cull: none\n"
		"  alphatest: ge128\n"
		"  albedo: texture/hair/hair_blonde\n"
		"  normal: texture/hair/hair_blonde_n\n"
		"  orm: texture/hair/hair_blonde_orm\n"
		"  roughness: 0.38\n"
		"}\n";
	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Parse(src, "texture/hair/hair_blonde.dfm", def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.hasCull && def.cull == df3::dfm::CullMode::None);
	EXPECT(def.hasTopLevelVisual);
	EXPECT(def.topLevelPbr.alphaTest == df3::dfm::AlphaTest::Ge128);
	EXPECT(def.albedo == "texture/hair/hair_blonde");
	EXPECT(def.topLevelPbr.normalKind == df3::dfm::NormalMapKind::Normal);
	EXPECT(def.topLevelPbr.physicalKind == df3::dfm::PhysicalMapKind::Orm);

	df3::dfm::MaterialDef gt0;
	EXPECT(df3::dfm::Parse("@version 2\n@kind dfm\nmaterial {\n  alphafunc: gt0\n}\n",
		"cutout.dfm", gt0, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(gt0.hasTopLevelVisual);
	EXPECT(gt0.topLevelPbr.alphaTest == df3::dfm::AlphaTest::Gt0);

	df3::dfm::MaterialDef bad;
	EXPECT(df3::dfm::Parse("@version 2\n@kind dfm\nmaterial {\n  alphatest: bogus\n}\n",
		"bad.dfm", bad, warnings, err));
	EXPECT(warnings.size() == 1);
	EXPECT(bad.topLevelPbr.alphaTest == df3::dfm::AlphaTest::None);
}

void TestEmissiveDirectFromDfm()
{
	const char* src =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  albedo: models/props/shuttle_console\n"
		"  orm: models/props/shuttle_console_orm\n"
		"  emissive: models/props/shuttle_console_em\n"
		"  emissive_scale: (1.80, 1.40, 2.20)\n"
		"}\n";
	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	EXPECT(df3::dfm::Load(src, "shuttle_console.dfm", nullptr, def, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(def.hasEmissive);
	EXPECT(def.emissive == "models/props/shuttle_console_em");
	EXPECT(std::fabs(def.emissiveScale[0] - 1.80f) < 1e-4f);
	EXPECT(std::fabs(def.emissiveScale[1] - 1.40f) < 1e-4f);
	EXPECT(std::fabs(def.emissiveScale[2] - 2.20f) < 1e-4f);
}

} // namespace

int main()
{
	TestPathMapping();
	TestHeaderValidation();
	TestSimplePbrMaterial();
	TestMultiStageAndDf3Keywords();
	TestStagelessSkyPreservesZeroStages();
	TestForwardCompatibilityWarnings();
	TestTypedLiquidParamsDirectFromDfm();
	TestTypedGlassDirectFromDfm();
	TestTypedSssDirectFromDfm();
	TestMacroVariationDirectFromDfm();
	TestIncludeAndExtendBase();
	TestDotAlphaGenRanges();
	TestTypedEnergyDirectFromDfm();
	TestTopLevelAlphaTestPbr();
	TestEmissiveDirectFromDfm();

	if (g_failures != 0)
	{
		std::fprintf(stderr, "dfm_test: %d failure(s)\n", g_failures);
		return EXIT_FAILURE;
	}
	std::printf("dfm_test: all checks passed\n");
	return EXIT_SUCCESS;
}
