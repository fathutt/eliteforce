/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "vk_shader_pak.h"

#include <cstdio>
#include <cstring>

namespace
{

// Everything read out of the pak is treated as hostile until proven otherwise;
// a truncated or crafted file must fail the open, not fault later during a draw.
struct PakHeader
{
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    char     profile[4];
};

static_assert(sizeof(PakHeader) == 16, "PakHeader must be 16 bytes");

void setErr(char* buf, size_t bufSize, const char* msg)
{
    if (buf != nullptr && bufSize > 0) {
        std::snprintf(buf, bufSize, "%s", msg);
    }
}

constexpr size_t kHeaderSize = sizeof(PakHeader);
constexpr size_t kEntrySize = 16;  // uint64 + uint32 + uint32, no padding

uint32_t readU32(const uint8_t* p)
{
    uint32_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

uint64_t readU64(const uint8_t* p)
{
    uint64_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

}  // namespace

bool ShaderPak::open(const void* data, size_t size, char* errBuf, size_t errBufSize)
{
    close();
    if (errBuf != nullptr && errBufSize > 0) {
        errBuf[0] = '\0';
    }

    if (data == nullptr || size < kHeaderSize) {
        setErr(errBuf, errBufSize, "shaders.pak is truncated (shorter than 16-byte header)");
        return false;
    }

    const uint8_t* base = static_cast<const uint8_t*>(data);

    const uint32_t magic = readU32(base + 0);
    if (magic != kShaderPakMagic) {
        if (errBuf != nullptr && errBufSize > 0) {
            std::snprintf(errBuf, errBufSize,
                "shaders.pak has invalid magic 0x%08x (expected 'DFSP' 0x%08x)",
                magic, kShaderPakMagic);
        }
        return false;
    }

    const uint32_t version = readU32(base + 4);
    if (version != kShaderPakVersion) {
        if (errBuf != nullptr && errBufSize > 0) {
            std::snprintf(errBuf, errBufSize,
                "shaders.pak version %u does not match expected version %u",
                version, kShaderPakVersion);
        }
        return false;
    }

    if (std::memcmp(base + 12, kShaderPakProfile, 4) != 0) {
        if (errBuf != nullptr && errBufSize > 0) {
            auto printable = [](uint8_t c) -> char { return (c >= 32 && c < 127) ? static_cast<char>(c) : '?'; };
            std::snprintf(errBuf, errBufSize,
                "shaders.pak profile '%c%c%c' rev %u does not match expected 'DF3' rev %u",
                printable(base[12]), printable(base[13]), printable(base[14]),
                static_cast<unsigned>(base[15]),
                static_cast<unsigned>(static_cast<uint8_t>(kShaderPakProfile[3])));
        }
        return false;
    }

    const uint32_t count = readU32(base + 8);

    // Table must fit, without the multiplication wrapping.
    if (count > (size - kHeaderSize) / kEntrySize) {
        setErr(errBuf, errBufSize, "shaders.pak entry count overflows file size");
        return false;
    }

    // The pak stores entries unaligned relative to the mapping, so parse into a
    // typed view only after validating each record.
    const uint8_t* table = base + kHeaderSize;
    const size_t blobsBegin = kHeaderSize + static_cast<size_t>(count) * kEntrySize;

    uint64_t previousHash = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* record = table + static_cast<size_t>(i) * kEntrySize;
        const uint64_t hash = readU64(record + 0);
        const uint32_t offset = readU32(record + 8);
        const uint32_t length = readU32(record + 12);

        // Sorted and unique: lookup depends on it, and a duplicate would mean
        // the packer let a hash collision through.
        if (i != 0 && hash <= previousHash) {
            setErr(errBuf, errBufSize, "shaders.pak entry table is not strictly sorted");
            return false;
        }
        previousHash = hash;

        if (offset < blobsBegin || length == 0) {
            setErr(errBuf, errBufSize, "shaders.pak entry has invalid offset or zero length");
            return false;
        }
        if (offset > size || length > size - offset) {
            setErr(errBuf, errBufSize, "shaders.pak entry runs past end of file");
            return false;
        }
        // SPIR-V is a word stream; anything else means a corrupt pak.
        if ((offset % 4) != 0 || (length % 4) != 0) {
            setErr(errBuf, errBufSize, "shaders.pak entry blob is not 4-byte aligned");
            return false;
        }
    }

    m_base = base;
    m_entries = reinterpret_cast<const Entry*>(table);
    m_count = count;
    m_size = size;
    return true;
}

void ShaderPak::close()
{
    m_base = nullptr;
    m_entries = nullptr;
    m_count = 0;
    m_size = 0;
}

const uint32_t* ShaderPak::find(uint64_t hash, size_t* outSizeBytes) const
{
    if (m_entries == nullptr) {
        return nullptr;
    }

    uint32_t low = 0;
    uint32_t high = m_count;
    while (low < high) {
        const uint32_t mid = low + (high - low) / 2;
        const uint8_t* record = reinterpret_cast<const uint8_t*>(m_entries) + static_cast<size_t>(mid) * kEntrySize;
        const uint64_t candidate = readU64(record);
        if (candidate < hash) {
            low = mid + 1;
        } else if (candidate > hash) {
            high = mid;
        } else {
            if (outSizeBytes != nullptr) {
                *outSizeBytes = readU32(record + 12);
            }
            return reinterpret_cast<const uint32_t*>(m_base + readU32(record + 8));
        }
    }
    return nullptr;
}
