/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// ENG-22: Pure JSON frame inspector and 3D AABB -> 2D screen-space projector.
// Zero engine or Vulkan dependencies so it can be unit-tested standalone and
// shared across DF1 / DF2 / DF3 / DF4.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace df3 {

struct FrameCameraInfo {
	float origin[3] = {0.0f, 0.0f, 0.0f};
	float angles[3] = {0.0f, 0.0f, 0.0f}; // pitch, yaw, roll (deg)
	float axis[3][3] = {
		{1.0f, 0.0f, 0.0f},
		{0.0f, 1.0f, 0.0f},
		{0.0f, 0.0f, 1.0f}
	};
	float fovX = 80.0f;
	float fovY = 50.0f;
	int viewWidth = 1280;
	int viewHeight = 720;
	bool inCinematic = false;
	bool dofEnable = false;
	float dofFocusDist = 0.0f;
	float dofFocusRange = 0.0f;
	float dofAperture = 0.0f;
	float dofMaxBlur = 0.0f;
};

struct FrameRendererInfo {
	float exposure = 1.0f;
	float exposureEV = 0.0f;
	bool exposureKnown = false;
	int drawShaders = 0;
	int drawSurfaces = 0;
	int drawVertices = 0;
	int drawTriangles = 0;
	uint64_t vramUsageBytes = 0;
	uint64_t vramBudgetBytes = 0;
	int debugViewMode = 0;
	std::string debugViewName = "off";
	uint32_t frameCount = 0;
	bool iblActive = false;
};

struct FrameCinematicInfo {
	bool active = false;
	std::string scriptName;
	int64_t elapsedMs = 0;
	bool paused = false;
};

struct FrameActorBox {
	int entNum = -1;
	std::string name;
	std::string classname;
	float origin[3] = {0.0f, 0.0f, 0.0f};
	float distance = 0.0f;
	int health = 0;
	bool isPlayer = false;
	bool visible = false;
	bool clipped = false;
	float screenMin[2] = {0.0f, 0.0f}; // normalized [0..1], top-left origin
	float screenMax[2] = {0.0f, 0.0f};
	float pixelMin[2] = {0.0f, 0.0f};
	float pixelMax[2] = {0.0f, 0.0f};
};

struct FrameDump {
	std::string mapName;
	int64_t timeMs = 0;
	FrameCameraInfo camera;
	FrameRendererInfo renderer;
	FrameCinematicInfo cinematic;
	std::vector<FrameActorBox> actors;
};

inline float ComputeExposureEV(float exposure) {
	if (!std::isfinite(exposure) || exposure <= 1e-6f) {
		return 0.0f;
	}
	return -std::log2(exposure);
}

inline void ComputeBasisFromQuakeAngles(const float anglesDeg[3], float outAxis[3][3]) {
	constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;
	const float sp = std::sin(anglesDeg[0] * kDeg2Rad);
	const float cp = std::cos(anglesDeg[0] * kDeg2Rad);
	const float sy = std::sin(anglesDeg[1] * kDeg2Rad);
	const float cy = std::cos(anglesDeg[1] * kDeg2Rad);
	const float sr = std::sin(anglesDeg[2] * kDeg2Rad);
	const float cr = std::cos(anglesDeg[2] * kDeg2Rad);

	// Forward
	outAxis[0][0] = cp * cy;
	outAxis[0][1] = cp * sy;
	outAxis[0][2] = -sp;

	// Left (= -Right in Quake/DF3 viewaxis)
	outAxis[1][0] = -(-1.0f * sr * sp * cy + -1.0f * cr * -sy);
	outAxis[1][1] = -(-1.0f * sr * sp * sy + -1.0f * cr * cy);
	outAxis[1][2] = -(-1.0f * sr * cp);

	// Up
	outAxis[2][0] = cr * sp * cy + -sr * -sy;
	outAxis[2][1] = cr * sp * sy + -sr * cy;
	outAxis[2][2] = cr * cp;
}

// Projects a world-space AABB [mins, maxs] into normalized [0..1] screen coords
// (top-left origin) and pixel coords using Quake/DF3 viewaxis (fwd, left, up).
// Clips box edges against `nearPlane` so actors straddling the camera never invert.
inline bool ProjectAabbToScreen(
	const FrameCameraInfo& cam,
	const float mins[3],
	const float maxs[3],
	FrameActorBox& outBox,
	float nearPlane = 1.0f) {
	outBox.visible = false;
	outBox.clipped = false;
	outBox.screenMin[0] = outBox.screenMin[1] = 0.0f;
	outBox.screenMax[0] = outBox.screenMax[1] = 0.0f;
	outBox.pixelMin[0] = outBox.pixelMin[1] = 0.0f;
	outBox.pixelMax[0] = outBox.pixelMax[1] = 0.0f;

	if (cam.fovX <= 0.1f || cam.fovX >= 179.9f ||
	    cam.fovY <= 0.1f || cam.fovY >= 179.9f ||
	    cam.viewWidth <= 0 || cam.viewHeight <= 0) {
		return false;
	}

	constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;
	const float tanHalfX = std::tan(cam.fovX * 0.5f * kDeg2Rad);
	const float tanHalfY = std::tan(cam.fovY * 0.5f * kDeg2Rad);
	if (tanHalfX <= 1e-6f || tanHalfY <= 1e-6f) {
		return false;
	}

	struct CamPt {
		float fwd;
		float left;
		float up;
	};

	CamPt corners[8];
	int inFrontCount = 0;
	for (int i = 0; i < 8; ++i) {
		const float wx = (i & 1) ? maxs[0] : mins[0];
		const float wy = (i & 2) ? maxs[1] : mins[1];
		const float wz = (i & 4) ? maxs[2] : mins[2];
		const float dx = wx - cam.origin[0];
		const float dy = wy - cam.origin[1];
		const float dz = wz - cam.origin[2];

		corners[i].fwd = dx * cam.axis[0][0] + dy * cam.axis[0][1] + dz * cam.axis[0][2];
		corners[i].left = dx * cam.axis[1][0] + dy * cam.axis[1][1] + dz * cam.axis[1][2];
		corners[i].up = dx * cam.axis[2][0] + dy * cam.axis[2][1] + dz * cam.axis[2][2];
		if (corners[i].fwd >= nearPlane) {
			++inFrontCount;
		}
	}

	if (inFrontCount == 0) {
		return false;
	}

	float minX = std::numeric_limits<float>::infinity();
	float minY = std::numeric_limits<float>::infinity();
	float maxX = -std::numeric_limits<float>::infinity();
	float maxY = -std::numeric_limits<float>::infinity();

	auto accumulatePt = [&](const CamPt& p) {
		const float invFwd = 1.0f / p.fwd;
		const float nx = (-p.left * invFwd) / tanHalfX;
		const float ny = (p.up * invFwd) / tanHalfY;
		const float sx = 0.5f * (nx + 1.0f);
		const float sy = 0.5f * (1.0f - ny);
		minX = std::min(minX, sx);
		minY = std::min(minY, sy);
		maxX = std::max(maxX, sx);
		maxY = std::max(maxY, sy);
	};

	for (int i = 0; i < 8; ++i) {
		if (corners[i].fwd >= nearPlane) {
			accumulatePt(corners[i]);
		}
	}

	if (inFrontCount < 8) {
		outBox.clipped = true;
		static constexpr int kEdges[12][2] = {
			{0, 1}, {2, 3}, {4, 5}, {6, 7},
			{0, 2}, {1, 3}, {4, 6}, {5, 7},
			{0, 4}, {1, 5}, {2, 6}, {3, 7}
		};
		for (const auto& edge : kEdges) {
			const CamPt& a = corners[edge[0]];
			const CamPt& b = corners[edge[1]];
			const bool aIn = a.fwd >= nearPlane;
			const bool bIn = b.fwd >= nearPlane;
			if (aIn != bIn) {
				const float denom = b.fwd - a.fwd;
				if (std::fabs(denom) > 1e-6f) {
					const float t = (nearPlane - a.fwd) / denom;
					CamPt clippedPt{
						nearPlane,
						a.left + (b.left - a.left) * t,
						a.up + (b.up - a.up) * t
					};
					accumulatePt(clippedPt);
				}
			}
		}
	}

	if (!std::isfinite(minX) || !std::isfinite(maxX) ||
	    !std::isfinite(minY) || !std::isfinite(maxY)) {
		return false;
	}

	if (maxX < 0.0f || minX > 1.0f || maxY < 0.0f || minY > 1.0f) {
		return false;
	}

	if (minX < 0.0f || maxX > 1.0f || minY < 0.0f || maxY > 1.0f) {
		outBox.clipped = true;
	}

	const float cMinX = std::clamp(minX, 0.0f, 1.0f);
	const float cMinY = std::clamp(minY, 0.0f, 1.0f);
	const float cMaxX = std::clamp(maxX, 0.0f, 1.0f);
	const float cMaxY = std::clamp(maxY, 0.0f, 1.0f);

	outBox.visible = true;
	outBox.screenMin[0] = cMinX;
	outBox.screenMin[1] = cMinY;
	outBox.screenMax[0] = cMaxX;
	outBox.screenMax[1] = cMaxY;
	outBox.pixelMin[0] = cMinX * static_cast<float>(cam.viewWidth);
	outBox.pixelMin[1] = cMinY * static_cast<float>(cam.viewHeight);
	outBox.pixelMax[0] = cMaxX * static_cast<float>(cam.viewWidth);
	outBox.pixelMax[1] = cMaxY * static_cast<float>(cam.viewHeight);
	return true;
}

inline std::string JsonEscapeString(std::string_view input) {
	std::string out;
	out.reserve(input.size() + 2);
	out.push_back('"');
	for (unsigned char c : input) {
		switch (c) {
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\b': out += "\\b"; break;
			case '\f': out += "\\f"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			default:
				if (c < 0x20) {
					char buf[8];
					std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
					out += buf;
				} else {
					out.push_back(static_cast<char>(c));
				}
				break;
		}
	}
	out.push_back('"');
	return out;
}

inline std::string JsonFormatFloat(float v) {
	if (!std::isfinite(v)) {
		return "0.0";
	}
	if (std::fabs(v) < 1e-6f) {
		v = 0.0f;
	}
	char buf[48];
	std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(v));
	return std::string(buf);
}

inline std::string FormatFrameDumpJson(const FrameDump& d) {
	std::string out;
	out.reserve(4096);

	auto appendVec3 = [&](const float v[3]) {
		out += "[";
		out += JsonFormatFloat(v[0]);
		out += ", ";
		out += JsonFormatFloat(v[1]);
		out += ", ";
		out += JsonFormatFloat(v[2]);
		out += "]";
	};

	auto appendRect4 = [&](const float mn[2], const float mx[2]) {
		out += "[";
		out += JsonFormatFloat(mn[0]);
		out += ", ";
		out += JsonFormatFloat(mn[1]);
		out += ", ";
		out += JsonFormatFloat(mx[0]);
		out += ", ";
		out += JsonFormatFloat(mx[1]);
		out += "]";
	};

	out += "{\n";
	out += "  \"schemaVersion\": 1,\n";
	out += "  \"map\": " + JsonEscapeString(d.mapName) + ",\n";
	out += "  \"timeMs\": " + std::to_string(d.timeMs) + ",\n";

	out += "  \"camera\": {\n";
	out += "    \"origin\": "; appendVec3(d.camera.origin); out += ",\n";
	out += "    \"angles\": "; appendVec3(d.camera.angles); out += ",\n";
	out += "    \"fovX\": " + JsonFormatFloat(d.camera.fovX) + ",\n";
	out += "    \"fovY\": " + JsonFormatFloat(d.camera.fovY) + ",\n";
	out += "    \"viewport\": [" + std::to_string(d.camera.viewWidth) + ", " + std::to_string(d.camera.viewHeight) + "],\n";
	out += std::string("    \"inCinematic\": ") + (d.camera.inCinematic ? "true" : "false") + ",\n";
	out += "    \"dof\": {\n";
	out += std::string("      \"enabled\": ") + (d.camera.dofEnable ? "true" : "false") + ",\n";
	out += "      \"focusDist\": " + JsonFormatFloat(d.camera.dofFocusDist) + ",\n";
	out += "      \"focusRange\": " + JsonFormatFloat(d.camera.dofFocusRange) + ",\n";
	out += "      \"aperture\": " + JsonFormatFloat(d.camera.dofAperture) + ",\n";
	out += "      \"maxBlur\": " + JsonFormatFloat(d.camera.dofMaxBlur) + "\n";
	out += "    }\n";
	out += "  },\n";

	out += "  \"renderer\": {\n";
	out += "    \"frameCount\": " + std::to_string(d.renderer.frameCount) + ",\n";
	out += "    \"exposure\": " + JsonFormatFloat(d.renderer.exposure) + ",\n";
	out += "    \"exposureEV\": " + JsonFormatFloat(d.renderer.exposureEV) + ",\n";
	out += std::string("    \"exposureKnown\": ") + (d.renderer.exposureKnown ? "true" : "false") + ",\n";
	out += "    \"drawShaders\": " + std::to_string(d.renderer.drawShaders) + ",\n";
	out += "    \"drawSurfaces\": " + std::to_string(d.renderer.drawSurfaces) + ",\n";
	out += "    \"drawVertices\": " + std::to_string(d.renderer.drawVertices) + ",\n";
	out += "    \"drawTriangles\": " + std::to_string(d.renderer.drawTriangles) + ",\n";
	out += "    \"vramUsageBytes\": " + std::to_string(d.renderer.vramUsageBytes) + ",\n";
	out += "    \"vramBudgetBytes\": " + std::to_string(d.renderer.vramBudgetBytes) + ",\n";
	out += "    \"debugViewMode\": " + std::to_string(d.renderer.debugViewMode) + ",\n";
	out += "    \"debugViewName\": " + JsonEscapeString(d.renderer.debugViewName) + ",\n";
	out += std::string("    \"iblActive\": ") + (d.renderer.iblActive ? "true" : "false") + "\n";
	out += "  },\n";

	out += "  \"cinematic\": {\n";
	out += std::string("    \"active\": ") + (d.cinematic.active ? "true" : "false") + ",\n";
	out += "    \"script\": " + JsonEscapeString(d.cinematic.scriptName) + ",\n";
	out += "    \"elapsedMs\": " + std::to_string(d.cinematic.elapsedMs) + ",\n";
	out += std::string("    \"paused\": ") + (d.cinematic.paused ? "true" : "false") + "\n";
	out += "  },\n";

	out += "  \"actors\": [";
	if (!d.actors.empty()) {
		out += "\n";
	}
	for (size_t i = 0; i < d.actors.size(); ++i) {
		const FrameActorBox& a = d.actors[i];
		out += "    {\n";
		out += "      \"entNum\": " + std::to_string(a.entNum) + ",\n";
		out += "      \"name\": " + JsonEscapeString(a.name) + ",\n";
		out += "      \"classname\": " + JsonEscapeString(a.classname) + ",\n";
		out += "      \"origin\": "; appendVec3(a.origin); out += ",\n";
		out += "      \"distance\": " + JsonFormatFloat(a.distance) + ",\n";
		out += "      \"health\": " + std::to_string(a.health) + ",\n";
		out += std::string("      \"isPlayer\": ") + (a.isPlayer ? "true" : "false") + ",\n";
		out += std::string("      \"visible\": ") + (a.visible ? "true" : "false") + ",\n";
		out += std::string("      \"clipped\": ") + (a.clipped ? "true" : "false") + ",\n";
		out += "      \"screenBbox\": "; appendRect4(a.screenMin, a.screenMax); out += ",\n";
		out += "      \"pixelBbox\": "; appendRect4(a.pixelMin, a.pixelMax); out += "\n";
		out += (i + 1 < d.actors.size()) ? "    },\n" : "    }\n";
	}
	out += d.actors.empty() ? "]\n" : "  ]\n";
	out += "}\n";
	return out;
}

} // namespace df3
