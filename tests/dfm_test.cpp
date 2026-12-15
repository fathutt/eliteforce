/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/asset/dfm.h"

#include <cstdio>
#include <cstdlib>
#include <string>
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
	df3::dfm::Document doc;
	std::string err;

	// Valid empty body after strict 2-line header (DF2 FMT-155 contract)
	EXPECT(df3::dfm::Parse("@version 1\n@kind dfm\n", doc, err));
	EXPECT(doc.body.empty());
	EXPECT(doc.stages.empty());

	// CRLF line endings accepted
	EXPECT(df3::dfm::Parse("@version 1\r\n@kind dfm\r\n# comment\r\n\r\ntranslucent\r\n", doc, err));
	EXPECT(doc.body.size() == 1);

	// Legacy "dfm 1" loudly refused
	EXPECT(!df3::dfm::Parse("dfm 1\ntranslucent\n", doc, err));
	EXPECT(!err.empty());

	// Wrong version refused
	EXPECT(!df3::dfm::Parse("@version 2\n@kind dfm\n", doc, err));

	// Wrong kind refused
	EXPECT(!df3::dfm::Parse("@version 1\n@kind ref\n", doc, err));

	// Missing line 2 refused
	EXPECT(!df3::dfm::Parse("@version 1\n", doc, err));

	// Comment on line 1 refused (header must be strictly lines 1 and 2)
	EXPECT(!df3::dfm::Parse("# comment\n@version 1\n@kind dfm\n", doc, err));

	// Malformed stage nesting refused
	EXPECT(!df3::dfm::Parse("@version 1\n@kind dfm\nstage\nstage\nend\nend\n", doc, err));
	EXPECT(!df3::dfm::Parse("@version 1\n@kind dfm\nend\n", doc, err));
	EXPECT(!df3::dfm::Parse("@version 1\n@kind dfm\nstage\n  map foo\n", doc, err));
}

void TestSimplePbrMaterial()
{
	const char* src =
		"@version 1\n"
		"@kind dfm\n"
		"# Simple single-stage PBR material\n"
		"normal texture/yavin/stone_n\n"
		"orm texture/yavin/stone_orm\n"
		"normal_scale 1.0 1.0 1.0\n"
		"roughness 0.8\n";

	df3::dfm::Document doc;
	std::string err;
	EXPECT(df3::dfm::Parse(src, doc, err));
	EXPECT(doc.stages.empty());

	std::string body;
	std::vector<std::string> warnings;
	EXPECT(df3::dfm::ToShaderBody(
		doc, "textures/yavin/stone", "texture/yavin/stone.dfm",
		df3::dfm::DefaultLighting::Lightmap, body, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(body.find("map $lightmap") != std::string::npos);
	EXPECT(body.find("map textures/yavin/stone") != std::string::npos);
	EXPECT(body.find("blendFunc GL_DST_COLOR GL_ZERO") != std::string::npos);
	EXPECT(body.find("normalMap texture/yavin/stone_n") != std::string::npos);
	EXPECT(body.find("ormMap texture/yavin/stone_orm") != std::string::npos);
	EXPECT(body.find("normalScale 1.0 1.0 1.0") != std::string::npos);
	EXPECT(body.find("roughness 0.8") != std::string::npos);

	// Same .dfm on a 3D model gets lightingDiffuse
	EXPECT(df3::dfm::ToShaderBody(
		doc, "models/props/crate", "model/props/crate.dfm",
		df3::dfm::DefaultLighting::Diffuse, body, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(body.find("rgbGen lightingDiffuse") != std::string::npos);
	EXPECT(body.find("normalMap texture/yavin/stone_n") != std::string::npos);
}

void TestMultiStageAndDf3Keywords()
{
	const char* src =
		"@version 1\n"
		"@kind dfm\n"
		"surface sky\n"
		"cull none\n"
		"nomip\n"
		"bake nolightmap\n"
		"backdrop_cube texture/stars\n"
		"stage\n"
		"  map texture/kejim/stars_scroll\n"
		"  blend one zero\n"
		"  normal_height texture/kejim/stars_nh\n"
		"  rmo texture/kejim/stars_rmo\n"
		"  rgb identity\n"
		"  alpha entity\n"
		"  alphatest ge128\n"
		"end\n";

	df3::dfm::Document doc;
	std::string err;
	EXPECT(df3::dfm::Parse(src, doc, err));
	EXPECT(doc.stages.size() == 1);

	std::string body;
	std::vector<std::string> warnings;
	EXPECT(df3::dfm::ToShaderBody(
		doc, "textures/kejim/stars_scroll", "texture/kejim/stars_scroll.dfm",
		df3::dfm::DefaultLighting::Lightmap, body, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(body.find("surfaceparm sky") != std::string::npos);
	EXPECT(body.find("cull disable") != std::string::npos);
	EXPECT(body.find("nomipmaps") != std::string::npos);
	EXPECT(body.find("q3map_nolightmap") != std::string::npos);
	EXPECT(body.find("df3BackdropCube texture/stars") != std::string::npos);
	EXPECT(body.find("blendFunc GL_ONE GL_ZERO") != std::string::npos);
	EXPECT(body.find("normalHeightMap texture/kejim/stars_nh") != std::string::npos);
	EXPECT(body.find("rmoMap texture/kejim/stars_rmo") != std::string::npos);
	EXPECT(body.find("rgbGen identity") != std::string::npos);
	EXPECT(body.find("alphaGen entity") != std::string::npos);
	EXPECT(body.find("alphaFunc ge128") != std::string::npos);
}

void TestStagelessSkyPreservesZeroStages()
{
	const char* src =
		"@version 1\n"
		"@kind dfm\n"
		"surface sky\n"
		"surface noimpact\n"
		"notc\n"
		"bake nolightmap\n"
		"sky textures/skies/yavin 512 -\n";

	df3::dfm::Document doc;
	std::string err;
	EXPECT(df3::dfm::Parse(src, doc, err));
	EXPECT(doc.stages.empty());

	std::string body;
	std::vector<std::string> warnings;
	EXPECT(df3::dfm::ToShaderBody(
		doc, "textures/skies/yavin", "texture/skies/yavin.dfm",
		df3::dfm::DefaultLighting::Lightmap, body, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(body.find("skyParms textures/skies/yavin 512 -") != std::string::npos);
	// Outer block has one '{' at index 0 and no inner stage '{'.
	EXPECT(body.find('{') == 0);
	EXPECT(body.find('{', 1) == std::string::npos);
}

void TestForwardCompatibilityWarnings()
{
	const char* src =
		"@version 1\n"
		"@kind dfm\n"
		"translucent\n"
		"rate 12\n"
		"sparkly_future_keyword 42\n";

	df3::dfm::Document doc;
	std::string err;
	EXPECT(df3::dfm::Parse(src, doc, err));

	std::string body;
	std::vector<std::string> warnings;
	EXPECT(df3::dfm::ToShaderBody(
		doc, "texture/test", "texture/test.dfm",
		df3::dfm::DefaultLighting::Diffuse, body, warnings, err));
	EXPECT(warnings.size() == 1);
	EXPECT(warnings[0].find("sparkly_future_keyword") != std::string::npos);
	EXPECT(body.find("blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA") != std::string::npos);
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

	// Verify .dfm typed overrides are extracted directly without emitting unknown warnings in ToShaderBody.
	const char* src =
		"@version 1\n"
		"@kind dfm\n"
		"liquid swamp\n"
		"liquid_clarity 48\n"
		"liquid_wave_scale 96\n"
		"liquid_wave_speed 0.6\n"
		"liquid_deep_color 0.04 0.07 0.02\n"
		"liquid_emissive 0.0 0.25 0.05\n"
		"liquid_emissive_contrast 0.4\n"
		"stage\n"
		"  map texture/yavin/swamp.png\n"
		"end\n";

	df3::dfm::Document doc;
	std::string err;
	EXPECT(df3::dfm::Parse(src, doc, err));

	df3::dfm::LiquidParams lp;
	std::vector<std::string> warnings;
	EXPECT(df3::dfm::ExtractLiquidParams(doc, lp, warnings));
	EXPECT(warnings.empty());
	EXPECT(lp.kind == df3::dfm::LiquidKind::Swamp);
	EXPECT(lp.kindExplicit);
	EXPECT(lp.hasOverrides);
	EXPECT(lp.clarity == 48.0f);
	EXPECT(lp.waveScale == 96.0f);
	EXPECT(lp.deepColor[1] > lp.deepColor[0]);
	EXPECT(lp.emissive[1] > 0.2f);
	EXPECT(lp.emissiveContrast > 0.35f);

	// ToShaderBody must NOT complain about liquid_* keys and must NOT emit fake Q3 directives for them.
	std::string body;
	std::vector<std::string> bodyWarnings;
	EXPECT(df3::dfm::ToShaderBody(
		doc, "textures/yavin/swamp", "texture/yavin/swamp.dfm",
		df3::dfm::DefaultLighting::Diffuse, body, bodyWarnings, err));
	EXPECT(bodyWarnings.empty());
	EXPECT(body.find("liquid_clarity") == std::string::npos);
}

void TestTypedGlassDfmLowering()
{
	const char* src =
		"@version 1\n"
		"@kind dfm\n"
		"glass\n"
		"glass_ior 1.52\n"
		"glass_thickness 2.5\n"
		"glass_roughness 0.05\n"
		"glass_fresnel 1.1\n"
		"glass_opacity 0.14\n"
		"glass_tint 0.88 0.96 1.00\n"
		"glass_specular 1.2\n"
		"normal texture/coruscant_v2/glass_window_n\n";

	df3::dfm::Document doc;
	std::string err;
	EXPECT(df3::dfm::Parse(src, doc, err));

	df3::dfm::GlassParams gp;
	std::vector<std::string> gpWarnings;
	EXPECT(df3::dfm::ExtractGlassParams(doc, gp, gpWarnings));
	EXPECT(gpWarnings.empty());
	EXPECT(gp.ior > 1.51f && gp.ior < 1.53f);
	EXPECT(gp.thickness > 2.4f && gp.thickness < 2.6f);
	EXPECT(gp.roughness > 0.04f && gp.roughness < 0.06f);
	EXPECT(gp.fresnel > 1.09f && gp.fresnel < 1.11f);
	EXPECT(gp.opacity > 0.13f && gp.opacity < 0.15f);
	EXPECT(gp.specular > 1.19f && gp.specular < 1.21f);
	EXPECT(gp.tint[2] > gp.tint[0]);

	std::string body;
	std::vector<std::string> bodyWarnings;
	EXPECT(df3::dfm::ToShaderBody(
		doc, "textures/coruscant_v2/glass_window", "texture/coruscant_v2/glass_window.dfm",
		df3::dfm::DefaultLighting::Lightmap, body, bodyWarnings, err));
	EXPECT(bodyWarnings.empty());
	EXPECT(body.find("surfaceparm trans") != std::string::npos);
	EXPECT(body.find("cull disable") != std::string::npos);
	EXPECT(body.find("q3map_nolightmap") != std::string::npos);
	EXPECT(body.find("normalMap texture/coruscant_v2/glass_window_n") != std::string::npos);
	EXPECT(body.find("glass_ior") == std::string::npos);
}

void TestTypedSssDfmLowering()
{
	const char* src =
		"@version 1\n"
		"@kind dfm\n"
		"normal texture/char/kyle_face_n\n"
		"orm texture/char/kyle_face_orm\n"
		"sss skin\n"
		"sss_color 0.85 0.25 0.15\n";

	df3::dfm::Document doc;
	std::string err;
	EXPECT(df3::dfm::Parse(src, doc, err));

	df3::dfm::SssParams sp;
	std::vector<std::string> spWarn;
	EXPECT(df3::dfm::ExtractSssParams(doc, sp, spWarn));
	EXPECT(spWarn.empty());
	EXPECT(sp.strength > 0.4f && sp.strength < 0.5f);
	EXPECT(sp.color[0] > sp.color[1] && sp.color[1] > sp.color[2]);

	std::string body;
	std::vector<std::string> warnings;
	EXPECT(df3::dfm::ToShaderBody(
		doc, "models/players/kyle/face", "model/players/kyle/face.dfm",
		df3::dfm::DefaultLighting::Diffuse, body, warnings, err));
	EXPECT(warnings.empty());
	EXPECT(body.find("sss_color") == std::string::npos);
	EXPECT(body.find("normalMap texture/char/kyle_face_n") != std::string::npos);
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
	TestTypedGlassDfmLowering();
	TestTypedSssDfmLowering();

	if (g_failures != 0)
	{
		std::fprintf(stderr, "dfm_test: %d failure(s)\n", g_failures);
		return EXIT_FAILURE;
	}
	std::printf("dfm_test: all checks passed\n");
	return EXIT_SUCCESS;
}
