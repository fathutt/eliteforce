/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "zip_pack.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace df3
{

namespace
{

constexpr uint32_t kSigLocalHeader = 0x04034B50U;
constexpr uint32_t kSigCentralDir  = 0x02014B50U;
constexpr uint32_t kSigEocd        = 0x06054B50U;

uint16_t ReadU16( const uint8_t *p )
{
	return (uint16_t)( (uint16_t)p[0] | ( (uint16_t)p[1] << 8 ) );
}

uint32_t ReadU32( const uint8_t *p )
{
	return (uint32_t)p[0]
		| ( (uint32_t)p[1] << 8 )
		| ( (uint32_t)p[2] << 16 )
		| ( (uint32_t)p[3] << 24 );
}

} // namespace

ZipPack::~ZipPack()
{
	Close();
}

void ZipPack::Close()
{
	m_entries.clear();
	m_lookup.clear();

	if ( m_base && !m_memoryBacked ) {
#if defined(_WIN32)
		UnmapViewOfFile( m_base );
#else
		munmap( const_cast<uint8_t *>( m_base ), m_size );
#endif
	}
	m_base = nullptr;
	m_size = 0;
	m_memoryBacked = false;

#if defined(_WIN32)
	if ( m_winMapping ) {
		CloseHandle( static_cast<HANDLE>( m_winMapping ) );
		m_winMapping = nullptr;
	}
	if ( m_winFile ) {
		CloseHandle( static_cast<HANDLE>( m_winFile ) );
		m_winFile = nullptr;
	}
#else
	if ( m_fd >= 0 ) {
		close( m_fd );
		m_fd = -1;
	}
#endif
}

bool ZipPack::OpenMemory( const uint8_t *data, size_t size, std::string &err )
{
	Close();
	if ( !data || size < 22 ) {
		err = "zip: empty or truncated memory archive";
		return false;
	}
	m_base = data;
	m_size = size;
	m_memoryBacked = true;
	if ( !ParseIndex( err ) ) {
		Close();
		return false;
	}
	return true;
}

bool ZipPack::OpenFile( const std::string &osPath, std::string &err )
{
	Close();
	if ( osPath.empty() ) {
		err = "zip: empty file path";
		return false;
	}

#if defined(_WIN32)
	HANDLE hFile = CreateFileA( osPath.c_str(), GENERIC_READ, FILE_SHARE_READ,
		nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr );
	if ( hFile == INVALID_HANDLE_VALUE ) {
		err = "zip: cannot open " + osPath;
		return false;
	}
	LARGE_INTEGER fileSize;
	if ( !GetFileSizeEx( hFile, &fileSize ) || fileSize.QuadPart < 22 ) {
		CloseHandle( hFile );
		err = "zip: file too small or unreadable: " + osPath;
		return false;
	}
	HANDLE hMap = CreateFileMappingA( hFile, nullptr, PAGE_READONLY, 0, 0, nullptr );
	if ( !hMap ) {
		CloseHandle( hFile );
		err = "zip: CreateFileMapping failed for " + osPath;
		return false;
	}
	void *view = MapViewOfFile( hMap, FILE_MAP_READ, 0, 0, 0 );
	if ( !view ) {
		CloseHandle( hMap );
		CloseHandle( hFile );
		err = "zip: MapViewOfFile failed for " + osPath;
		return false;
	}
	m_winFile = hFile;
	m_winMapping = hMap;
	m_base = static_cast<const uint8_t *>( view );
	m_size = static_cast<size_t>( fileSize.QuadPart );
	m_memoryBacked = false;
#else
	const int fd = open( osPath.c_str(), O_RDONLY );
	if ( fd < 0 ) {
		err = "zip: cannot open " + osPath;
		return false;
	}
	struct stat st;
	if ( fstat( fd, &st ) != 0 || st.st_size < 22 ) {
		close( fd );
		err = "zip: file too small or unreadable: " + osPath;
		return false;
	}
	void *mapped = mmap( nullptr, static_cast<size_t>( st.st_size ), PROT_READ, MAP_PRIVATE, fd, 0 );
	if ( mapped == MAP_FAILED ) {
		close( fd );
		err = "zip: mmap failed for " + osPath;
		return false;
	}
	m_fd = fd;
	m_base = static_cast<const uint8_t *>( mapped );
	m_size = static_cast<size_t>( st.st_size );
	m_memoryBacked = false;
#endif

	if ( !ParseIndex( err ) ) {
		Close();
		return false;
	}
	return true;
}

std::string ZipPack::NormalizeKey( const char *s )
{
	std::string out;
	if ( !s ) {
		return out;
	}
	while ( *s == '/' || *s == '\\' ) {
		++s;
	}
	out.reserve( std::strlen( s ) );
	for ( ; *s; ++s ) {
		unsigned char c = static_cast<unsigned char>( *s );
		if ( c == '\\' ) {
			out.push_back( '/' );
		} else if ( c >= 'A' && c <= 'Z' ) {
			out.push_back( static_cast<char>( c - 'A' + 'a' ) );
		} else {
			out.push_back( static_cast<char>( c ) );
		}
	}
	return out;
}

bool ZipPack::ParseIndex( std::string &err )
{
	// Locate End of Central Directory (EOCD) scanning backwards up to 65557 bytes.
	const size_t maxBack = std::min<size_t>( m_size, 22 + 65535 );
	const size_t minPos = m_size - maxBack;
	size_t eocdPos = m_size;
	for ( size_t pos = m_size - 22; ; --pos ) {
		if ( ReadU32( m_base + pos ) == kSigEocd ) {
			const uint16_t commentLen = ReadU16( m_base + pos + 20 );
			if ( pos + 22 + commentLen == m_size ) {
				eocdPos = pos;
				break;
			}
		}
		if ( pos == minPos ) {
			break;
		}
	}
	if ( eocdPos == m_size ) {
		err = "zip: EOCD signature not found";
		return false;
	}

	const uint16_t diskNo = ReadU16( m_base + eocdPos + 4 );
	const uint16_t cdDisk = ReadU16( m_base + eocdPos + 6 );
	if ( diskNo != 0 || cdDisk != 0 ) {
		err = "zip: multi-disk archives are not supported";
		return false;
	}

	const uint16_t entryCount = ReadU16( m_base + eocdPos + 10 );
	const uint32_t cdSize = ReadU32( m_base + eocdPos + 12 );
	const uint32_t cdOffset = ReadU32( m_base + eocdPos + 16 );
	if ( (uint64_t)cdOffset + (uint64_t)cdSize > m_size ) {
		err = "zip: central directory exceeds archive bounds";
		return false;
	}

	m_entries.reserve( entryCount );
	m_lookup.reserve( entryCount );

	size_t cur = cdOffset;
	const size_t cdEnd = (size_t)cdOffset + (size_t)cdSize;
	for ( uint16_t i = 0; i < entryCount; ++i ) {
		if ( cur + 46 > cdEnd ) {
			err = "zip: truncated central directory entry";
			return false;
		}
		if ( ReadU32( m_base + cur ) != kSigCentralDir ) {
			err = "zip: bad central directory signature";
			return false;
		}

		const uint16_t flags = ReadU16( m_base + cur + 8 );
		const uint16_t method = ReadU16( m_base + cur + 10 );
		const uint32_t crc32Val = ReadU32( m_base + cur + 16 );
		const uint32_t compSize = ReadU32( m_base + cur + 20 );
		const uint32_t uncompSize = ReadU32( m_base + cur + 24 );
		const uint16_t nameLen = ReadU16( m_base + cur + 28 );
		const uint16_t extraLen = ReadU16( m_base + cur + 30 );
		const uint16_t commentLen = ReadU16( m_base + cur + 32 );
		const uint32_t localHdrOff = ReadU32( m_base + cur + 42 );

		const size_t nextCur = cur + 46 + nameLen + extraLen + commentLen;
		if ( nextCur > cdEnd ) {
			err = "zip: central directory variable fields out of range";
			return false;
		}

		if ( flags & 0x01U ) {
			err = "zip: encrypted entries are not supported";
			return false;
		}
		if ( method != 0 && method != 8 ) {
			err = "zip: unsupported compression method (only STORE=0 and DEFLATE=8)";
			return false;
		}

		std::string name( reinterpret_cast<const char *>( m_base + cur + 46 ), nameLen );
		cur = nextCur;

		// Skip directory entries (trailing '/').
		if ( name.empty() || name.back() == '/' ) {
			continue;
		}

		// Resolve exact payload offset from the local file header.
		if ( (uint64_t)localHdrOff + 30 > m_size ) {
			err = "zip: local header out of bounds for " + name;
			return false;
		}
		if ( ReadU32( m_base + localHdrOff ) != kSigLocalHeader ) {
			err = "zip: bad local header signature for " + name;
			return false;
		}
		const uint16_t localNameLen = ReadU16( m_base + localHdrOff + 26 );
		const uint16_t localExtraLen = ReadU16( m_base + localHdrOff + 28 );
		const uint64_t dataOff = (uint64_t)localHdrOff + 30ULL + localNameLen + localExtraLen;
		if ( dataOff + compSize > m_size ) {
			err = "zip: entry payload exceeds archive bounds for " + name;
			return false;
		}
		if ( method == 0 && compSize != uncompSize ) {
			err = "zip: STORE entry size mismatch for " + name;
			return false;
		}

		ZipEntry e;
		e.name = std::move( name );
		e.dataOffset = dataOff;
		e.compSize = compSize;
		e.uncompSize = uncompSize;
		e.crc32 = crc32Val;
		e.method = method;

		const size_t idx = m_entries.size();
		const std::string key = NormalizeKey( e.name.c_str() );
		m_entries.push_back( std::move( e ) );
		m_lookup[key] = idx;
	}

	return true;
}

int ZipPack::FindEntry( const char *qpath ) const
{
	if ( !qpath || !qpath[0] ) {
		return -1;
	}
	const auto it = m_lookup.find( NormalizeKey( qpath ) );
	if ( it == m_lookup.end() ) {
		return -1;
	}
	return static_cast<int>( it->second );
}

const uint8_t *ZipPack::StoreSpan( size_t idx, size_t *outSize ) const
{
	if ( !m_base || idx >= m_entries.size() ) {
		return nullptr;
	}
	const ZipEntry &e = m_entries[idx];
	if ( e.method != 0 ) {
		return nullptr;
	}
	if ( outSize ) {
		*outSize = static_cast<size_t>( e.uncompSize );
	}
	return m_base + e.dataOffset;
}

bool ZipPack::ReadStoreSlice( size_t idx, uint64_t offset, void *dst, size_t len, size_t *outRead ) const
{
	if ( outRead ) {
		*outRead = 0;
	}
	if ( !m_base || idx >= m_entries.size() ) {
		return false;
	}
	const ZipEntry &e = m_entries[idx];
	if ( e.method != 0 ) {
		return false;
	}
	if ( offset >= e.uncompSize || len == 0 ) {
		return true;
	}
	if ( !dst ) {
		return false;
	}
	const size_t avail = static_cast<size_t>( e.uncompSize - offset );
	const size_t take = std::min( len, avail );
	std::memcpy( dst, m_base + e.dataOffset + offset, take );
	if ( outRead ) {
		*outRead = take;
	}
	return true;
}

bool ZipPack::ReadEntry( size_t idx, void *dst, size_t dstLen, bool verifyCrc ) const
{
	if ( !m_base || idx >= m_entries.size() ) {
		return false;
	}
	const ZipEntry &e = m_entries[idx];
	if ( e.uncompSize == 0 ) {
		return !verifyCrc || e.crc32 == 0;
	}
	if ( !dst || dstLen < e.uncompSize ) {
		return false;
	}

	if ( e.method == 0 ) {
		std::memcpy( dst, m_base + e.dataOffset, static_cast<size_t>( e.uncompSize ) );
	} else if ( e.method == 8 ) {
		z_stream zs{};
		zs.next_in = const_cast<Bytef *>( reinterpret_cast<const Bytef *>( m_base + e.dataOffset ) );
		zs.avail_in = static_cast<uInt>( e.compSize );
		zs.next_out = static_cast<Bytef *>( dst );
		zs.avail_out = static_cast<uInt>( e.uncompSize );

		if ( inflateInit2( &zs, -MAX_WBITS ) != Z_OK ) {
			return false;
		}
		const int rc = inflate( &zs, Z_FINISH );
		const uint64_t totalOut = zs.total_out;
		inflateEnd( &zs );
		if ( rc != Z_STREAM_END || totalOut != e.uncompSize ) {
			return false;
		}
	} else {
		return false;
	}

	if ( verifyCrc ) {
		const uLong got = ::crc32( 0L, Z_NULL, 0 );
		const uLong calc = ::crc32( got, static_cast<const Bytef *>( dst ), static_cast<uInt>( e.uncompSize ) );
		if ( static_cast<uint32_t>( calc ) != e.crc32 ) {
			return false;
		}
	}
	return true;
}

} // namespace df3
