/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// VFS-01 + VFS-02: Round-trip tests for df3::ZipPack (mmap file-backed and
// memory-backed 4096-aligned .zip, STORE zero-copy/O(1) slicing, stateless
// DEFLATE across df3Jobs worker threads, and error refusals).

#include "src/core/jobs.h"
#include "src/core/zip_pack.h"

#include <zlib.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{

int g_checks = 0;
int g_failures = 0;

#define CHECK( cond )                                                                 \
	do {                                                                              \
		++g_checks;                                                                   \
		if ( !( cond ) ) {                                                            \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );    \
			++g_failures;                                                             \
		}                                                                             \
	} while ( 0 )

void AppendU16( std::vector<uint8_t> &b, uint16_t v )
{
	b.push_back( (uint8_t)( v & 0xFFU ) );
	b.push_back( (uint8_t)( ( v >> 8 ) & 0xFFU ) );
}

void AppendU32( std::vector<uint8_t> &b, uint32_t v )
{
	b.push_back( (uint8_t)( v & 0xFFU ) );
	b.push_back( (uint8_t)( ( v >> 8 ) & 0xFFU ) );
	b.push_back( (uint8_t)( ( v >> 16 ) & 0xFFU ) );
	b.push_back( (uint8_t)( ( v >> 24 ) & 0xFFU ) );
}

struct TestItem
{
	std::string name;
	std::vector<uint8_t> raw;
	bool store;
};

// Build a valid 4096-aligned ZIP buffer matching tools/package/pack_zip.py.
std::vector<uint8_t> BuildAlignedZip( const std::vector<TestItem> &items )
{
	std::vector<uint8_t> out;
	std::vector<uint8_t> cd;

	for ( const auto &it : items ) {
		const uint32_t crc = static_cast<uint32_t>(
			::crc32( 0L, it.raw.empty() ? Z_NULL : it.raw.data(), (uInt)it.raw.size() ) );
		std::vector<uint8_t> payload;
		uint16_t method = 0;
		if ( it.store || it.raw.empty() ) {
			method = 0;
			payload = it.raw;
		} else {
			method = 8;
			z_stream zs{};
			CHECK( deflateInit2( &zs, 6, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY ) == Z_OK );
			payload.resize( deflateBound( &zs, (uLong)it.raw.size() ) );
			zs.next_in = const_cast<Bytef *>( it.raw.data() );
			zs.avail_in = (uInt)it.raw.size();
			zs.next_out = payload.data();
			zs.avail_out = (uInt)payload.size();
			CHECK( deflate( &zs, Z_FINISH ) == Z_STREAM_END );
			payload.resize( zs.total_out );
			deflateEnd( &zs );
		}

		const uint32_t localOff = (uint32_t)out.size();
		std::vector<uint8_t> extra;
		if ( method == 0 && !it.raw.empty() ) {
			const size_t base = (size_t)localOff + 30 + it.name.size();
			const size_t rem = base % 4096;
			if ( rem != 0 ) {
				size_t pad = 4096 - rem;
				if ( pad < 4 ) pad += 4096;
				AppendU16( extra, 0xD3DFU );
				AppendU16( extra, (uint16_t)( pad - 4 ) );
				extra.resize( pad, 0 );
			}
		}

		AppendU32( out, 0x04034B50U );
		AppendU16( out, 20 );
		AppendU16( out, 0 );
		AppendU16( out, method );
		AppendU16( out, 0 );
		AppendU16( out, 0x0021 );
		AppendU32( out, crc );
		AppendU32( out, (uint32_t)payload.size() );
		AppendU32( out, (uint32_t)it.raw.size() );
		AppendU16( out, (uint16_t)it.name.size() );
		AppendU16( out, (uint16_t)extra.size() );
		out.insert( out.end(), it.name.begin(), it.name.end() );
		out.insert( out.end(), extra.begin(), extra.end() );
		out.insert( out.end(), payload.begin(), payload.end() );

		AppendU32( cd, 0x02014B50U );
		AppendU16( cd, 20 );
		AppendU16( cd, 20 );
		AppendU16( cd, 0 );
		AppendU16( cd, method );
		AppendU16( cd, 0 );
		AppendU16( cd, 0x0021 );
		AppendU32( cd, crc );
		AppendU32( cd, (uint32_t)payload.size() );
		AppendU32( cd, (uint32_t)it.raw.size() );
		AppendU16( cd, (uint16_t)it.name.size() );
		AppendU16( cd, 0 );
		AppendU16( cd, 0 );
		AppendU16( cd, 0 );
		AppendU16( cd, 0 );
		AppendU32( cd, 0 );
		AppendU32( cd, localOff );
		cd.insert( cd.end(), it.name.begin(), it.name.end() );
	}

	const uint32_t cdOff = (uint32_t)out.size();
	out.insert( out.end(), cd.begin(), cd.end() );
	AppendU32( out, 0x06054B50U );
	AppendU16( out, 0 );
	AppendU16( out, 0 );
	AppendU16( out, (uint16_t)items.size() );
	AppendU16( out, (uint16_t)items.size() );
	AppendU32( out, (uint32_t)cd.size() );
	AppendU32( out, cdOff );
	AppendU16( out, 0 );
	return out;
}

void VerifyPack( const df3::ZipPack &pack, const std::vector<TestItem> &items )
{
	CHECK( pack.IsOpen() );
	CHECK( pack.EntryCount() == items.size() );

	// Case-insensitive + backslash lookup & alignment checks.
	for ( size_t i = 0; i < items.size(); ++i ) {
		const int idx = pack.FindEntry( items[i].name.c_str() );
		CHECK( idx >= 0 );
		if ( idx < 0 ) continue;
		const df3::ZipEntry &e = pack.Entry( (size_t)idx );
		CHECK( e.uncompSize == items[i].raw.size() );
		if ( items[i].store && !items[i].raw.empty() ) {
			CHECK( e.IsStore() );
			CHECK( e.IsAligned4096() );
			size_t spanSz = 0;
			const uint8_t *span = pack.StoreSpan( (size_t)idx, &spanSz );
			CHECK( span != nullptr && spanSz == items[i].raw.size() );
			if ( span ) {
				CHECK( std::memcmp( span, items[i].raw.data(), spanSz ) == 0 );
			}
			// O(1) slice read
			std::vector<uint8_t> slice( 32 );
			size_t got = 0;
			const uint64_t off = items[i].raw.size() > 40 ? 17 : 0;
			CHECK( pack.ReadStoreSlice( (size_t)idx, off, slice.data(), slice.size(), &got ) );
			CHECK( got > 0 && std::memcmp( slice.data(), items[i].raw.data() + off, got ) == 0 );
		} else if ( !items[i].store ) {
			CHECK( !e.IsStore() );
			CHECK( pack.StoreSpan( (size_t)idx, nullptr ) == nullptr );
		}
		std::vector<uint8_t> buf( items[i].raw.size() );
		CHECK( pack.ReadEntry( (size_t)idx, buf.empty() ? nullptr : buf.data(), buf.size(), true ) );
		CHECK( buf == items[i].raw );
	}

	// Case-insensitive slash normalization check.
	CHECK( pack.FindEntry( "TEXT\\EN\\ENGINE.DEF" ) == pack.FindEntry( "text/en/engine.def" ) );
	CHECK( pack.FindEntry( "/level/test.dfw" ) == pack.FindEntry( "level/test.dfw" ) );
	CHECK( pack.FindEntry( "does/not/exist" ) == -1 );
}

void TestConcurrentWorkerReads( const df3::ZipPack &pack, const std::vector<TestItem> &items )
{
	df3Jobs::Init( 4 );
	struct Ctx {
		const df3::ZipPack *pack;
		const std::vector<TestItem> *items;
		std::atomic<int> failures{ 0 };
	} ctx{ &pack, &items };

	df3Jobs::Counter done;
	df3Jobs::Dispatch(
		[]( void *user, unsigned idx ) noexcept {
			auto *c = static_cast<Ctx *>( user );
			const auto &it = ( *c->items )[idx % c->items->size()];
			const int ei = c->pack->FindEntry( it.name.c_str() );
			if ( ei < 0 ) {
				c->failures.fetch_add( 1 );
				return;
			}
			std::vector<uint8_t> buf( it.raw.size() );
			if ( !c->pack->ReadEntry( (size_t)ei, buf.empty() ? nullptr : buf.data(), buf.size(), true )
				 || buf != it.raw ) {
				c->failures.fetch_add( 1 );
			}
		},
		&ctx,
		64,
		1,
		&done );
	df3Jobs::Wait( &done );
	df3Jobs::Shutdown();
	CHECK( ctx.failures.load() == 0 );
}

void TestRefusals()
{
	df3::ZipPack p;
	std::string err;
	const uint8_t junk[32] = { 1, 2, 3, 4 };
	CHECK( !p.OpenMemory( junk, sizeof( junk ), err ) );
	CHECK( !p.OpenMemory( nullptr, 0, err ) );
	CHECK( !p.OpenFile( "/nonexistent/path/to/archive.zip", err ) );
}

} // namespace

int main()
{
	std::vector<TestItem> items;
	{
		std::vector<uint8_t> bin( 8192 );
		for ( size_t i = 0; i < bin.size(); ++i ) bin[i] = (uint8_t)( ( i * 37 + 11 ) & 0xFF );
		items.push_back( { "level/test.dfw", std::move( bin ), true } );
	}
	{
		std::string txt;
		for ( int i = 0; i < 200; ++i ) txt += "ENGINE_KEY_" + std::to_string( i ) + " \"Hello DF3 world\"\n";
		items.push_back( { "text/en/engine.def", std::vector<uint8_t>( txt.begin(), txt.end() ), false } );
	}
	{
		std::vector<uint8_t> tex( 5000, 0xAB );
		items.push_back( { "texture/albedo.ktx2", std::move( tex ), true } );
	}
	items.push_back( { "empty.txt", {}, true } );

	const std::vector<uint8_t> zipBytes = BuildAlignedZip( items );

	// 1. Memory-backed open (PKG-01 path).
	{
		df3::ZipPack memPack;
		std::string err;
		CHECK( memPack.OpenMemory( zipBytes.data(), zipBytes.size(), err ) );
		CHECK( memPack.IsMemoryBacked() );
		VerifyPack( memPack, items );
		TestConcurrentWorkerReads( memPack, items );
	}

	// 2. File-backed mmap open (VFS-01 path).
	{
		const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "df3_zip_pack_test.zip";
		{
			std::ofstream f( tmp, std::ios::binary );
			f.write( reinterpret_cast<const char *>( zipBytes.data() ), (std::streamsize)zipBytes.size() );
		}
		df3::ZipPack filePack;
		std::string err;
		CHECK( filePack.OpenFile( tmp.string(), err ) );
		CHECK( !filePack.IsMemoryBacked() );
		VerifyPack( filePack, items );
		TestConcurrentWorkerReads( filePack, items );
		filePack.Close();
		std::error_code ec;
		std::filesystem::remove( tmp, ec );
	}

	TestRefusals();

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "zip_pack_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "zip_pack_test: %d check(s) passed\n", g_checks );
	return 0;
}
