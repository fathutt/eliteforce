// Unit tests for ENG-14 hot reload:
// - Path classification (assets, .dfm, .rml/.rcss, .dfl, .dfw, shaders.pak; scripts ignored per ICA-05)
// - Canonical image alias matching (plural/singular, extensions)
// - .dfm last-known-good parse (dfscript @version 2) and .dfl geometryHash validation
// - Headless RmlUi live reload: .rcss ReloadStyleSheet, malformed .rml rejection (last-known-good),
//   valid .rml reload, and Rml::ReleaseTextures() re-query callback verification.

#include "asset/dfl.h"
#include "asset/dfm.h"
#include "core/dfm_load.h"
#include "client/cl_hotreload.h"
#include "render/vulkan/vk_spv_validate.h"

#ifdef DF3_RMLUI
#include <RmlUi/Core.h>
#endif

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static int g_failures = 0;

#define CHECK(cond, msg)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			std::fprintf(stderr, "FAIL (%s:%d): %s\n", __FILE__, __LINE__,    \
			             (msg));                                              \
			++g_failures;                                                     \
		}                                                                     \
	} while (0)

static void testPathClassification() {
	using df3::ClassifyHotReloadPath;
	using df3::ExtractLevelBaseName;
	using df3::HotReloadKind;

	CHECK(ClassifyHotReloadPath("shaders.pak") == HotReloadKind::ShaderPak, "shaders.pak");
	CHECK(ClassifyHotReloadPath("assets/SHADERS.PAK") == HotReloadKind::ShaderPak, "assets/SHADERS.PAK");
	CHECK(ClassifyHotReloadPath("shaders/spv/bloom_frag_spv.spv") == HotReloadKind::ShaderSpv, "shaders/spv/*.spv");
	CHECK(ClassifyHotReloadPath("assets/shaders/spv/VERT_FOG_ONLY_LINEAR.SPV") == HotReloadKind::ShaderSpv, "uppercase .SPV");
	CHECK(ClassifyHotReloadPath("bloom_frag_spv.spv") == HotReloadKind::ShaderSpv, "bare .spv");
	CHECK(ClassifyHotReloadPath("spirv/bloom_frag_spv.spv.d") == HotReloadKind::None, ".spv.d depfile ignored");
	CHECK(ClassifyHotReloadPath("rml/df3.rcss") == HotReloadKind::RmlStyle, ".rcss");
	CHECK(ClassifyHotReloadPath("rml/settings.rml") == HotReloadKind::RmlDocument, ".rml");
	CHECK(ClassifyHotReloadPath("texture/yavin/wall.dfm") == HotReloadKind::Material, ".dfm");
	CHECK(ClassifyHotReloadPath("texture/yavin/wall.png") == HotReloadKind::Image, ".png");
	CHECK(ClassifyHotReloadPath("textures\\yavin\\wall.TGA") == HotReloadKind::Image, ".TGA");
	CHECK(ClassifyHotReloadPath("gfx/ui/logo.jpeg") == HotReloadKind::Image, ".jpeg");
	CHECK(ClassifyHotReloadPath("texture/coruscant_v2/wall.ktx2") == HotReloadKind::Image, ".ktx2 2D");
	CHECK(ClassifyHotReloadPath("light/coruscant_ibl_0_prefilter.ktx2") == HotReloadKind::Image, ".ktx2 IBL");
	CHECK(ClassifyHotReloadPath("model/map_objects/coruscant/desk.dfo") == HotReloadKind::ModelDfo, ".dfo model");
	CHECK(ClassifyHotReloadPath("model/players/_humanoid/walk.clip.dfo") == HotReloadKind::None, ".clip.dfo ignored");
	CHECK(ClassifyHotReloadPath("light/yavin1b.dfl") == HotReloadKind::LightingDfl, ".dfl");
	CHECK(ClassifyHotReloadPath("level/yavin1b.dfw") == HotReloadKind::LevelDfw, ".dfw");
	CHECK(ClassifyHotReloadPath("luts/imperial_cold.cube") == HotReloadKind::ColorLut, ".cube 3D LUT");
	CHECK(ClassifyHotReloadPath("LUTS\\Borg_Cube.CUBE") == HotReloadKind::ColorLut, "uppercase .CUBE 3D LUT");

	// ENG-21: sequence scripts under script(s)/ hot-reload; data manifests and legacy .ibi stay excluded
	CHECK(ClassifyHotReloadPath("game.dfscript") == HotReloadKind::None, "game.dfscript ignored");
	CHECK(ClassifyHotReloadPath("fx/explosions.dfscript") == HotReloadKind::None, "data .dfscript ignored");
	CHECK(ClassifyHotReloadPath("script/yavin1b/intro.dfscript") == HotReloadKind::ScriptDfscript, "script/*.dfscript");
	CHECK(ClassifyHotReloadPath("SCRIPTS\\Coruscant\\Intro.DFSCRIPT") == HotReloadKind::ScriptDfscript, "SCRIPTS/*.DFSCRIPT");
	CHECK(ClassifyHotReloadPath("scripts/yavin1b/intro.ibi") == HotReloadKind::None, ".ibi ignored");
	CHECK(ClassifyHotReloadPath("text/en/engine.def") == HotReloadKind::None, ".def ignored");

	CHECK(ExtractLevelBaseName("level/yavin1b.dfw") == "yavin1b", "extract .dfw base");
	CHECK(ExtractLevelBaseName("LIGHT\\Yavin1B.DFL") == "yavin1b", "extract .dfl base");
	CHECK(ExtractLevelBaseName("maps/kejim_post.bsp") == "kejim_post", "extract .bsp base");

	CHECK(df3::ExtractShaderVariantName("shaders/spv/bloom_frag_spv.spv") == "bloom_frag_spv", "extract .spv stem");
	CHECK(df3::ExtractShaderVariantName("spirv\\Vert_Tx0_Ident.SPV") == "vert_tx0_ident", "extract backslash .SPV stem");
	CHECK(df3::ExtractShaderVariantName("bloom_frag_spv") == "bloom_frag_spv", "extract bare variant");
	CHECK(df3::ExtractShaderVariantName("") == "", "empty variant rejected");
	CHECK(df3::ExtractShaderVariantName(".spv") == "", "dot-only .spv rejected");
	CHECK(df3::ExtractShaderVariantName("dir/.spv") == "", "dir/.spv rejected");
	CHECK(df3::ExtractShaderVariantName("foo.bar.spv") == "", "extra dot rejected");
}

static void testSpirvValidation() {
	char err[160] = {};
	df3::SpirvValidateInfo info{};

	// Valid minimal SPIR-V 1.6 header (5 words)
	const uint32_t validWords[6] = { 0x07230203u, 0x00010600u, 0x000D000Bu, 16u, 0u, 0x00020011u };
	CHECK(df3::ValidateSpirvBinary(validWords, sizeof(validWords), err, sizeof(err), &info), "valid SPIR-V accepted");
	CHECK(info.ok && info.versionMajor == 1 && info.versionMinor == 6 && info.bound == 16, "SPIR-V version & bound decoded");

	// Empty / null / truncated / unaligned size
	CHECK(!df3::ValidateSpirvBinary(nullptr, 0, err, sizeof(err)), "null rejected");
	CHECK(!df3::ValidateSpirvBinary(validWords, 0, err, sizeof(err)), "zero length rejected");
	CHECK(!df3::ValidateSpirvBinary(validWords, 16, err, sizeof(err)), "short <20B rejected");
	CHECK(!df3::ValidateSpirvBinary(validWords, 22, err, sizeof(err)), "non-4B-aligned rejected");

	// Wrong magic (big-endian or garbage)
	uint32_t badMagic[5] = { 0x03022307u, 0x00010600u, 0u, 10u, 0u };
	CHECK(!df3::ValidateSpirvBinary(badMagic, sizeof(badMagic), err, sizeof(err)), "wrong magic rejected");

	// Malformed version word
	uint32_t badVer1[5] = { 0x07230203u, 0x00000000u, 0u, 10u, 0u };
	CHECK(!df3::ValidateSpirvBinary(badVer1, sizeof(badVer1), err, sizeof(err)), "version 0.0 rejected");
	uint32_t badVer2[5] = { 0x07230203u, 0xFF010600u, 0u, 10u, 0u };
	CHECK(!df3::ValidateSpirvBinary(badVer2, sizeof(badVer2), err, sizeof(err)), "non-zero reserved version bits rejected");

	// Zero ID bound
	uint32_t zeroBound[5] = { 0x07230203u, 0x00010500u, 0u, 0u, 0u };
	CHECK(!df3::ValidateSpirvBinary(zeroBound, sizeof(zeroBound), err, sizeof(err)), "zero ID bound rejected");

	// Non-zero schema
	uint32_t badSchema[5] = { 0x07230203u, 0x00010500u, 0u, 10u, 1u };
	CHECK(!df3::ValidateSpirvBinary(badSchema, sizeof(badSchema), err, sizeof(err)), "non-zero schema rejected");
}

static void testImageAliasMatching() {
	using df3::dfm::ImageAliasKind;
	using df3::dfm::MatchImageAlias;

	CHECK(MatchImageAlias("textures/yavin/wall.tga", "texture/yavin/wall.png") == ImageAliasKind::Direct,
	      "plural tga matches singular png");
	CHECK(MatchImageAlias("textures/yavin/wall", "texture/yavin/wall.PNG") == ImageAliasKind::Direct,
	      "extensionless matches PNG");
	CHECK(MatchImageAlias("textures/coruscant_v2/wall.png", "texture/coruscant_v2/wall.ktx2") == ImageAliasKind::Direct,
	      "png matches ktx2");
	CHECK(MatchImageAlias("textures/yavin/wall_orm.png", "texture/yavin/wall.png") == ImageAliasKind::None,
	      "_orm does not falsely match albedo");
	CHECK(MatchImageAlias("textures/yavin/other.png", "texture/yavin/wall.png") == ImageAliasKind::None,
	      "different stem does not match");
}

static void testDfmAndDflValidation() {
	// Valid .dfm (@version 2) parses cleanly into typed MaterialDef
	df3::dfm::MaterialDef def;
	std::vector<std::string> warnings;
	std::string err;
	const char* validDfm =
		"@version 2\n"
		"@kind dfm\n"
		"material {\n"
		"  albedo: texture/yavin/wall.png\n"
		"  normal: texture/yavin/wall_n.png\n"
		"}\n";
	CHECK(df3::dfm::Parse(validDfm, "texture/yavin/wall.dfm", def, warnings, err), "valid .dfm parses");
	CHECK(warnings.empty(), "valid .dfm has no warnings");
	CHECK(def.albedo == "texture/yavin/wall.png", "albedo parsed");
	CHECK(def.topLevelPbr.normalMap == "texture/yavin/wall_n.png", "normal parsed");

	// Broken .dfm (missing header / legacy v1 / unclosed block) is rejected without crashing
	df3::dfm::MaterialDef badDef;
	CHECK(!df3::dfm::Parse("albedo: foo.png\n", "bad.dfm", badDef, warnings, err), "missing @version 2 rejected");
	CHECK(!df3::dfm::Parse("@version 1\n@kind dfm\nalbedo foo.png\n", "v1.dfm", badDef, warnings, err),
	      "legacy @version 1 rejected");
	CHECK(!df3::dfm::Parse("@version 2\n@kind dfm\nmaterial {\n  stage0 {\n    map: foo.png\n}\n", "unclosed.dfm", badDef, warnings, err),
	      "unclosed stage rejected");

	// .dfl geometryHash validation: matching hash succeeds, mismatch or corrupt fails
	dfl::LightFile src;
	src.geometryHash = 0x1122334455667788ULL;
	src.bakerVersion = 1;
	src.lightmapFormat = dfl::LightmapFormat::Rgba8Srgb;
	dfl::LightmapPage page;
	page.width = 2;
	page.height = 2;
	page.pixels.assign(2 * 2 * 4, 180);
	src.pages.push_back(page);

	std::vector<uint8_t> bytes;
	CHECK(dfl::WriteBytes(src, bytes, err), "dfl::WriteBytes succeeds");

	dfl::LightFile decoded;
	CHECK(dfl::ReadBytes(bytes.data(), bytes.size(), src.geometryHash, decoded, err),
	      "dfl::ReadBytes accepts matching geometryHash");
	CHECK(!dfl::ReadBytes(bytes.data(), bytes.size(), src.geometryHash ^ 1ULL, decoded, err),
	      "dfl::ReadBytes rejects mismatched geometryHash");
	CHECK(!dfl::ReadBytes(bytes.data(), bytes.size() / 2, src.geometryHash, decoded, err),
	      "dfl::ReadBytes rejects truncated .dfl");
}

#ifdef DF3_RMLUI
namespace {

class TestSystemInterface final : public Rml::SystemInterface {
public:
	bool countingErrors = false;
	int errorCount = 0;

	double GetElapsedTime() override { return 0.0; }
	bool LogMessage(Rml::Log::Type type, const Rml::String& /*message*/) override {
		if (countingErrors && (type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT)) {
			++errorCount;
		}
		return true;
	}
};

class TestRenderInterface final : public Rml::RenderInterface {
public:
	int loadTextureCalls = 0;
	int releaseTextureCalls = 0;
	Rml::TextureHandle nextHandle = 1;

	Rml::CompiledGeometryHandle CompileGeometry(
		Rml::Span<const Rml::Vertex> /*vertices*/,
		Rml::Span<const int> /*indices*/
	) override {
		return 1;
	}
	void RenderGeometry(
		Rml::CompiledGeometryHandle /*geometry*/,
		Rml::Vector2f /*translation*/,
		Rml::TextureHandle /*texture*/
	) override {}
	void ReleaseGeometry(Rml::CompiledGeometryHandle /*geometry*/) override {}

	Rml::TextureHandle LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& /*source*/) override {
		++loadTextureCalls;
		textureDimensions = { 64, 64 };
		return nextHandle++;
	}
	Rml::TextureHandle GenerateTexture(
		Rml::Span<const Rml::byte> /*source*/,
		Rml::Vector2i /*sourceDimensions*/
	) override {
		return nextHandle++;
	}
	void ReleaseTexture(Rml::TextureHandle /*texture*/) override {
		++releaseTextureCalls;
	}

	void EnableScissorRegion(bool /*enable*/) override {}
	void SetScissorRegion(Rml::Rectanglei /*region*/) override {}
};

class TestFileInterface final : public Rml::FileInterface {
public:
	fs::path root;

	Rml::FileHandle Open(const Rml::String& path) override {
		const fs::path full = root / path;
		std::FILE* f = std::fopen(full.string().c_str(), "rb");
		return reinterpret_cast<Rml::FileHandle>(f);
	}
	void Close(Rml::FileHandle file) override {
		if (file) {
			std::fclose(reinterpret_cast<std::FILE*>(file));
		}
	}
	size_t Read(void* buffer, size_t size, Rml::FileHandle file) override {
		return file ? std::fread(buffer, 1, size, reinterpret_cast<std::FILE*>(file)) : 0;
	}
	bool Seek(Rml::FileHandle file, long offset, int origin) override {
		return file && std::fseek(reinterpret_cast<std::FILE*>(file), offset, origin) == 0;
	}
	size_t Tell(Rml::FileHandle file) override {
		return file ? static_cast<size_t>(std::ftell(reinterpret_cast<std::FILE*>(file))) : 0;
	}
};

class TestFontEngineInterface final : public Rml::FontEngineInterface {
public:
	Rml::FontMetrics metrics{};

	Rml::FontFaceHandle GetFontFaceHandle(
		const Rml::String& /*family*/,
		Rml::Style::FontStyle /*style*/,
		Rml::Style::FontWeight /*weight*/,
		int /*size*/
	) override {
		return 1;
	}
	const Rml::FontMetrics& GetFontMetrics(Rml::FontFaceHandle /*handle*/) override {
		metrics.size = 16;
		metrics.ascent = 12.0f;
		metrics.descent = -4.0f;
		metrics.line_spacing = 18.0f;
		metrics.x_height = 8.0f;
		metrics.underline_position = -2.0f;
		metrics.underline_thickness = 1.0f;
		return metrics;
	}
	int GetStringWidth(Rml::FontFaceHandle /*handle*/, Rml::StringView string, const Rml::TextShapingContext& /*ctx*/, Rml::Character /*prior*/) override {
		return static_cast<int>(string.size()) * 8;
	}
	int GenerateString(
		Rml::RenderManager& /*renderManager*/,
		Rml::FontFaceHandle /*handle*/,
		Rml::FontEffectsHandle /*effects*/,
		Rml::StringView /*string*/,
		Rml::Vector2f /*position*/,
		Rml::ColourbPremultiplied /*colour*/,
		float /*opacity*/,
		const Rml::TextShapingContext& /*ctx*/,
		Rml::TexturedMeshList& /*meshList*/
	) override {
		return 0;
	}
};

void writeFile(const fs::path& p, const std::string& s) {
	std::ofstream out(p, std::ios::binary | std::ios::trunc);
	out.write(s.data(), static_cast<std::streamsize>(s.size()));
	out.flush();
}

} // namespace

static void testRmlUiHotReload(const fs::path& baseDir) {
	std::error_code ec;
	fs::remove_all(baseDir, ec);
	fs::create_directories(baseDir / "rml", ec);
	CHECK(!ec, "create rml temp dir");

	const fs::path rcssPath = baseDir / "rml" / "style.rcss";
	const fs::path rmlPath = baseDir / "rml" / "screen.rml";

	writeFile(rcssPath, "body { width: 100%; height: 100%; }\n#panel { display: block; width: 120px; height: 40px; }\n");
	writeFile(rmlPath,
	          "<rml><head><link type=\"text/rcss\" href=\"style.rcss\"/></head>"
	          "<body><div id=\"panel\"><img src=\"icon.png\"/></div></body></rml>\n");

	TestSystemInterface sysIface;
	TestRenderInterface renderIface;
	TestFileInterface fileIface;
	TestFontEngineInterface fontIface;
	fileIface.root = baseDir;

	Rml::SetSystemInterface(&sysIface);
	Rml::SetRenderInterface(&renderIface);
	Rml::SetFileInterface(&fileIface);
	Rml::SetFontEngineInterface(&fontIface);
	const bool inited = Rml::Initialise();
	CHECK(inited, "Rml::Initialise");
	if (!inited) {
		fs::remove_all(baseDir, ec);
		return;
	}

	Rml::Context* ctx = Rml::CreateContext("test", Rml::Vector2i(640, 480));
	CHECK(ctx != nullptr, "Rml::CreateContext");
	if (ctx) {
		Rml::ElementDocument* doc = ctx->LoadDocument("rml/screen.rml");
		CHECK(doc != nullptr, "initial LoadDocument");
		if (doc) {
			doc->Show();
			ctx->Update();
			ctx->Render();

			Rml::Element* panel = doc->GetElementById("panel");
			CHECK(panel != nullptr && static_cast<int>(panel->GetBox().GetSize().x) == 120,
			      "initial stylesheet width == 120");
			CHECK(renderIface.loadTextureCalls >= 1, "initial render loaded img texture");

			// 1. Live .rcss hot reload updates computed style without replacing document pointer
			writeFile(rcssPath, "body { width: 100%; height: 100%; }\n#panel { display: block; width: 260px; height: 40px; }\n");
			Rml::Factory::ClearStyleSheetCache();
			Rml::Factory::ClearTemplateCache();
			doc->ReloadStyleSheet();
			ctx->Update();
			CHECK(static_cast<int>(panel->GetBox().GetSize().x) == 260,
			      "ReloadStyleSheet updated width to 260 in-place");

			// 2. Malformed .rml triggers LT_ERROR and must be rejected while keeping old doc alive
			writeFile(rmlPath, "<rml><head></head><body><div id=\"broken\"></span></body></rml>\n");
			Rml::Factory::ClearStyleSheetCache();
			Rml::Factory::ClearTemplateCache();
			sysIface.countingErrors = true;
			sysIface.errorCount = 0;
			Rml::ElementDocument* badCandidate = ctx->LoadDocument("rml/screen.rml");
			sysIface.countingErrors = false;
			CHECK(sysIface.errorCount > 0, "malformed .rml produces LT_ERROR");
			if (badCandidate) {
				badCandidate->Close();
				ctx->Update();
			}
			// Original doc still intact
			CHECK(doc->GetElementById("panel") != nullptr, "last-known-good document preserved after malformed edit");

			// 3. Valid .rml edit replaces document cleanly
			writeFile(rmlPath,
			          "<rml><head><link type=\"text/rcss\" href=\"style.rcss\"/></head>"
			          "<body><div id=\"panel_v2\"><img src=\"icon.png\"/></div></body></rml>\n");
			Rml::Factory::ClearStyleSheetCache();
			Rml::Factory::ClearTemplateCache();
			sysIface.countingErrors = true;
			sysIface.errorCount = 0;
			Rml::ElementDocument* nextDoc = ctx->LoadDocument("rml/screen.rml");
			sysIface.countingErrors = false;
			CHECK(nextDoc != nullptr && sysIface.errorCount == 0, "valid .rml reloads with 0 errors");
			if (nextDoc) {
				doc->Close();
				doc = nextDoc;
				doc->Show();
				ctx->Update();
				CHECK(doc->GetElementById("panel_v2") != nullptr, "reloaded document exposes new DOM");
			}

			// 4. Rml::ReleaseTextures() invalidates cached textures and forces LoadTexture on next Render
			const int loadsBefore = renderIface.loadTextureCalls;
			const int releasesBefore = renderIface.releaseTextureCalls;
			Rml::ReleaseTextures();
			CHECK(renderIface.releaseTextureCalls > releasesBefore, "ReleaseTextures invoked ReleaseTexture");
			ctx->Update();
			ctx->Render();
			CHECK(renderIface.loadTextureCalls > loadsBefore, "next Render re-queried LoadTexture");
		}
		Rml::RemoveContext("test");
	}

	Rml::Shutdown();
	fs::remove_all(baseDir, ec);
}
#endif

int main(int argc, char** argv) {
	testPathClassification();
	testSpirvValidation();
	testImageAliasMatching();
	testDfmAndDflValidation();

#ifdef DF3_RMLUI
	const fs::path baseDir = (argc > 1 && argv[1] && argv[1][0])
		? fs::path(argv[1])
		: (fs::temp_directory_path() / "df3_hot_reload_test");
	testRmlUiHotReload(baseDir);
#endif

	if (g_failures != 0) {
		std::fprintf(stderr, "hot_reload_test: %d failure(s)\n", g_failures);
		return 1;
	}
	std::printf("hot_reload_test: OK\n");
	return 0;
}
