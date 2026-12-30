#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace df3 {

enum class HotReloadKind : uint8_t {
	None = 0,
	ShaderPak,
	ShaderSpv,
	RmlStyle,
	RmlDocument,
	Material,
	Image,
	ModelDfo,
	LightingDfl,
	LevelDfw,
	ScriptDfscript,
	ColorLut,
};

inline std::string ToLowerNormalizedPath(std::string_view path) {
	std::string out;
	out.reserve(path.size());
	for (unsigned char c : path) {
		if (c == '\\') {
			out.push_back('/');
		} else {
			out.push_back(static_cast<char>(std::tolower(c)));
		}
	}
	while (!out.empty() && out.front() == '/') {
		out.erase(out.begin());
	}
	return out;
}

inline bool PathEndsWith(std::string_view s, std::string_view suffix) {
	return s.size() >= suffix.size() &&
	       s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

inline HotReloadKind ClassifyHotReloadPath(std::string_view relativePath) {
	const std::string p = ToLowerNormalizedPath(relativePath);
	if (p.empty()) {
		return HotReloadKind::None;
	}
	// Legacy compiled ICARUS scripts never hot-reload.
	if (PathEndsWith(p, ".ibi")) {
		return HotReloadKind::None;
	}
	// ENG-21 / CIN-03: Sequence scripts under script/, scripts/, or cinematics/ hot-reload in devMode.
	// Data manifests like game.dfscript stay excluded.
	if (PathEndsWith(p, ".dfscript")) {
		if (p.rfind("script/", 0) == 0 || p.rfind("scripts/", 0) == 0 || p.rfind("cinematics/", 0) == 0) {
			return HotReloadKind::ScriptDfscript;
		}
		return HotReloadKind::None;
	}
	if (p == "shaders.pak" || PathEndsWith(p, "/shaders.pak")) {
		return HotReloadKind::ShaderPak;
	}
	if (PathEndsWith(p, ".spv")) {
		return HotReloadKind::ShaderSpv;
	}
	if (PathEndsWith(p, ".rcss")) {
		return HotReloadKind::RmlStyle;
	}
	if (PathEndsWith(p, ".rml")) {
		return HotReloadKind::RmlDocument;
	}
	if (PathEndsWith(p, ".dfm")) {
		return HotReloadKind::Material;
	}
	if (PathEndsWith(p, ".png") || PathEndsWith(p, ".tga") ||
	    PathEndsWith(p, ".jpg") || PathEndsWith(p, ".jpeg") ||
	    PathEndsWith(p, ".ktx2")) {
		return HotReloadKind::Image;
	}
	if (PathEndsWith(p, ".dfo") && !PathEndsWith(p, ".clip.dfo") && !PathEndsWith(p, ".anim.dfo")) {
		return HotReloadKind::ModelDfo;
	}
	if (PathEndsWith(p, ".dfl")) {
		return HotReloadKind::LightingDfl;
	}
	if (PathEndsWith(p, ".dfw")) {
		return HotReloadKind::LevelDfw;
	}
	if (PathEndsWith(p, ".cube")) {
		return HotReloadKind::ColorLut;
	}
	return HotReloadKind::None;
}

// Extracts bare map base name from "level/<map>.dfw" or "light/<map>.dfl"
// (or "<map>.dfw"/"<map>.dfl"). Returns empty if no filename stem exists.
inline std::string ExtractLevelBaseName(std::string_view relativePath) {
	std::string p = ToLowerNormalizedPath(relativePath);
	if (p.rfind("level/", 0) == 0) {
		p.erase(0, 6);
	} else if (p.rfind("light/", 0) == 0) {
		p.erase(0, 6);
	} else if (p.rfind("maps/", 0) == 0) {
		p.erase(0, 5);
	}
	const size_t dot = p.find_last_of('.');
	const size_t slash = p.find_last_of('/');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
		p.erase(dot);
	}
	return p;
}

// SHD-18: Extracts lowercase SPIR-V shader variant name from a file path or bare
// variant name (e.g. "assets/shaders/spv/bloom_frag_spv.spv" -> "bloom_frag_spv").
// Returns empty string for empty stems or names containing extra dots/slashes.
inline std::string ExtractShaderVariantName(std::string_view path) {
	std::string p = ToLowerNormalizedPath(path);
	const size_t slash = p.find_last_of('/');
	if (slash != std::string::npos) {
		p.erase(0, slash + 1);
	}
	if (PathEndsWith(p, ".spv")) {
		p.erase(p.size() - 4);
	}
	if (p.empty() || p.find('.') != std::string::npos) {
		return {};
	}
	return p;
}

} // namespace df3
