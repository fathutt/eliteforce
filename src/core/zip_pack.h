/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// VFS-01 / PKG-01: Thin read-only ZIP container reader supporting:
//   - File-backed archives via OS mmap / MapViewOfFile (zero-copy STORE)
//   - Memory-backed archives (embedded assets.zip in PKG-01)
//   - 4096-byte aligned STORE entries (zero-lock memcpy / O(1) sliced seek)
//   - Stateless thread-safe DEFLATE decompression via stack-local zlib streams
//     (safe concurrently from df3Jobs worker threads with zero locks)

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace df3
{

struct ZipEntry
{
	std::string	name;
	uint64_t	dataOffset = 0;
	uint64_t	compSize = 0;
	uint64_t	uncompSize = 0;
	uint32_t	crc32 = 0;
	uint16_t	method = 0; // 0 = STORE, 8 = DEFLATE

	bool IsStore() const { return method == 0; }
	bool IsAligned4096() const { return method == 0 && ( dataOffset % 4096ULL ) == 0; }
};

class ZipPack
{
public:
	ZipPack() = default;
	~ZipPack();

	ZipPack( const ZipPack & ) = delete;
	ZipPack &operator=( const ZipPack & ) = delete;

	// Open a file-backed .zip archive via read-only memory mapping.
	bool OpenFile( const std::string &osPath, std::string &err );

	// Open a non-owning read-only view over an in-memory .zip archive (PKG-01).
	// The caller must keep [data, data + size) valid for the lifetime of ZipPack.
	bool OpenMemory( const uint8_t *data, size_t size, std::string &err );

	void Close();

	bool IsOpen() const { return m_base != nullptr && m_size > 0; }
	bool IsMemoryBacked() const { return m_memoryBacked; }
	size_t ArchiveSize() const { return m_size; }
	size_t EntryCount() const { return m_entries.size(); }
	const ZipEntry &Entry( size_t idx ) const { return m_entries[idx]; }

	// Case-insensitive, slash-normalized lookup. Returns -1 if not found.
	int FindEntry( const char *qpath ) const;

	// Stateless, thread-safe whole-entry read into caller buffer.
	// dstLen must be >= entry.uncompSize. Returns true on exact read (with CRC check).
	bool ReadEntry( size_t idx, void *dst, size_t dstLen, bool verifyCrc = false ) const;

	// Direct zero-copy pointer for STORE entries (nullptr for DEFLATE or invalid idx).
	const uint8_t *StoreSpan( size_t idx, size_t *outSize ) const;

	// O(1) sliced read for STORE entries. Fails for DEFLATE entries.
	bool ReadStoreSlice( size_t idx, uint64_t offset, void *dst, size_t len, size_t *outRead ) const;

private:
	bool ParseIndex( std::string &err );
	static std::string NormalizeKey( const char *s );

	const uint8_t							*m_base = nullptr;
	size_t									m_size = 0;
	bool									m_memoryBacked = false;
#if defined(_WIN32)
	void									*m_winFile = nullptr;
	void									*m_winMapping = nullptr;
#else
	int										m_fd = -1;
#endif
	std::vector<ZipEntry>					m_entries;
	std::unordered_map<std::string, size_t>	m_lookup;
};

} // namespace df3
