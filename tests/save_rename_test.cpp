/*
===========================================================================
Copyright (C) 2026, DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// SAV-20: Atomic savegame rename must report failure and never delete an
// existing destination file before rename succeeds.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "../src/core/fs_atomic_rename.h"

namespace fs = std::filesystem;

static int checks = 0;
static int failures = 0;

#define CHECK( cond, msg ) do { \
	checks++; \
	if ( !(cond) ) { \
		failures++; \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg ); \
	} \
} while ( 0 )

static std::string ReadAll( const fs::path& p ) {
	std::ifstream in( p, std::ios::binary );
	return std::string( (std::istreambuf_iterator<char>( in )), std::istreambuf_iterator<char>() );
}

static void WriteAll( const fs::path& p, const std::string& data ) {
	std::ofstream out( p, std::ios::binary | std::ios::trunc );
	out.write( data.data(), static_cast<std::streamsize>( data.size() ) );
}

int main() {
	std::error_code ec;
	const fs::path root = fs::temp_directory_path( ec ) / "df3_save_rename_test";
	fs::remove_all( root, ec );
	fs::create_directories( root, ec );
	CHECK( !ec, "create temp test directory" );

	// 1. Overwriting an existing save replaces it atomically and removes source.
	{
		const fs::path src = root / "current.sav";
		const fs::path dst = root / "slot1.sav";
		WriteAll( dst, "OLD_SAVE_DATA" );
		WriteAll( src, "NEW_SAVE_DATA" );

		const bool ok = FS_AtomicRenameOSPath( src.string().c_str(), dst.string().c_str() );
		CHECK( ok, "atomic overwrite should succeed" );
		CHECK( !fs::exists( src ), "source should be gone after rename" );
		CHECK( fs::exists( dst ) && ReadAll( dst ) == "NEW_SAVE_DATA",
			"destination should hold new save data" );
	}

	// 2. Missing source must fail and MUST leave existing destination intact.
	//    (The old remove(dst); rename(src, dst) sequence destroyed dst here.)
	{
		const fs::path missing = root / "does_not_exist.sav";
		const fs::path dst = root / "precious.sav";
		WriteAll( dst, "PRECIOUS_OLD_SAVE" );

		const bool ok = FS_AtomicRenameOSPath( missing.string().c_str(), dst.string().c_str() );
		CHECK( !ok, "rename from missing source must fail" );
		CHECK( fs::exists( dst ) && ReadAll( dst ) == "PRECIOUS_OLD_SAVE",
			"existing destination must survive failed rename" );
	}

	// 3. Destination occupied by a non-empty directory must fail and leave both intact.
	{
		const fs::path src = root / "current_dir_test.sav";
		const fs::path dst_dir = root / "blocked.sav";
		const fs::path marker = dst_dir / "keep";
		WriteAll( src, "NEW_SAVE_BLOCKED" );
		fs::create_directories( dst_dir, ec );
		WriteAll( marker, "KEEP" );

		const bool ok = FS_AtomicRenameOSPath( src.string().c_str(), dst_dir.string().c_str() );
		CHECK( !ok, "rename over a directory must fail" );
		CHECK( fs::exists( src ) && ReadAll( src ) == "NEW_SAVE_BLOCKED",
			"source must remain intact on failed rename over directory" );
		CHECK( fs::is_directory( dst_dir ) && fs::exists( marker ),
			"destination directory must remain intact" );
	}

	fs::remove_all( root, ec );

	std::printf( "save_rename_test: %d checks, %d failures\n", checks, failures );
	return failures ? 1 : 0;
}
