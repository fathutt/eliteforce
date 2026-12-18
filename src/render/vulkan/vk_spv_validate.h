// SHD-18: Pure C++ SPIR-V binary header validator (zero Vulkan/engine deps).
// Rejects truncated, unaligned, or corrupt .spv binaries before vkCreateShaderModule
// so live dev hot reload always preserves last-known-good shader modules.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace df3 {

inline constexpr uint32_t kSpirvMagic = 0x07230203u;
inline constexpr size_t kSpirvHeaderWords = 5;
inline constexpr size_t kSpirvHeaderBytes = kSpirvHeaderWords * sizeof(uint32_t);

struct SpirvValidateInfo {
	bool ok = false;
	uint32_t versionMajor = 0;
	uint32_t versionMinor = 0;
	uint32_t generator = 0;
	uint32_t bound = 0;
};

inline bool ValidateSpirvBinary(const void* data,
                                size_t size,
                                char* errBuf = nullptr,
                                size_t errBufSize = 0,
                                SpirvValidateInfo* outInfo = nullptr) {
	auto setErr = [&](const char* msg) {
		if (errBuf && errBufSize > 0) {
			std::snprintf(errBuf, errBufSize, "%s", msg);
		}
		if (outInfo) {
			*outInfo = SpirvValidateInfo{};
		}
		return false;
	};

	if (!data || size == 0) {
		return setErr("empty SPIR-V binary");
	}
	if (size < kSpirvHeaderBytes) {
		return setErr("SPIR-V binary shorter than 20-byte header");
	}
	if ((size & 3u) != 0u) {
		return setErr("SPIR-V byte size is not a multiple of 4");
	}

	uint32_t header[kSpirvHeaderWords];
	std::memcpy(header, data, sizeof(header));

	if (header[0] != kSpirvMagic) {
		return setErr("invalid SPIR-V magic (expected 0x07230203)");
	}

	const uint32_t ver = header[1];
	const uint32_t major = (ver >> 16) & 0xFFu;
	const uint32_t minor = (ver >> 8) & 0xFFu;
	if ((ver & 0xFF0000FFu) != 0u || major < 1u || major > 2u) {
		return setErr("unsupported or malformed SPIR-V version word");
	}

	if (header[3] == 0u) {
		return setErr("invalid SPIR-V ID bound (0)");
	}

	if (header[4] != 0u) {
		return setErr("unsupported non-zero SPIR-V schema word");
	}

	if (errBuf && errBufSize > 0) {
		errBuf[0] = '\0';
	}
	if (outInfo) {
		outInfo->ok = true;
		outInfo->versionMajor = major;
		outInfo->versionMinor = minor;
		outInfo->generator = header[2];
		outInfo->bound = header[3];
	}
	return true;
}

} // namespace df3
