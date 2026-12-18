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

// ENG-09: Verify snapshot overflow accounting for 600+ visible entities across
// both pool (512) and MAX_SNAPSHOT_ENTITIES (1024) limits, plus rate-limiting.

#include <cstdio>

#include "../src/server/sv_snapshot_warn.h"

static int checks = 0;
static int failures = 0;

#define CHECK( cond, msg ) do { \
	checks++; \
	if ( !(cond) ) { \
		failures++; \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg ); \
	} \
} while ( 0 )

int main() {
	constexpr int kMaxSnapshotEntities = 1024;
	constexpr int kDefaultPool = 512; // sv_init.cpp: 2 * 4 * 64

	// 1. 650 visible entities on odd snapshot against 512-slot pool:
	//    keeps 511 (pool - 1), counts 139 dropped instead of silent discard.
	{
		int kept = 0;
		int dropped = 0;
		for ( int i = 0; i < 650; i++ ) {
			SV_SnapshotTryAcceptEntity( kept, dropped, kMaxSnapshotEntities, kDefaultPool, true );
		}
		CHECK( kept == 511, "odd snapshot keeps pool-1 (511) entities" );
		CHECK( dropped == 139, "odd snapshot counts 139 dropped entities" );
		CHECK( SV_SnapshotPoolExcess( kept, kDefaultPool ) == 0, "odd snapshot has no pool excess" );
	}

	// 2. 650 visible entities on even snapshot against 512-slot pool:
	//    all 650 accepted by builder, 138 excess flagged against pool cap.
	{
		int kept = 0;
		int dropped = 0;
		for ( int i = 0; i < 650; i++ ) {
			SV_SnapshotTryAcceptEntity( kept, dropped, kMaxSnapshotEntities, kDefaultPool, false );
		}
		CHECK( kept == 650, "even snapshot builder accepts 650" );
		CHECK( dropped == 0, "even snapshot builder drop count is 0" );
		CHECK( SV_SnapshotPoolExcess( kept, kDefaultPool ) == 138, "even snapshot reports 138 pool excess" );
	}

	// 3. 1200 visible entities against legacy 1024 cap with large pool:
	//    keeps 1024, counts 176 dropped.
	{
		int kept = 0;
		int dropped = 0;
		for ( int i = 0; i < 1200; i++ ) {
			SV_SnapshotTryAcceptEntity( kept, dropped, kMaxSnapshotEntities, 2048, true );
		}
		CHECK( kept == 1024, "1024 cap keeps 1024" );
		CHECK( dropped == 176, "1024 cap counts 176 dropped" );
	}

	// 3b. ARC-98: 4096-entity snapshot cap accepts 4096 and reports overflow beyond 4096.
	{
		constexpr int kMaxSnapshot4096 = 4096;
		int kept = 0;
		int dropped = 0;
		for ( int i = 0; i < 4200; i++ ) {
			SV_SnapshotTryAcceptEntity( kept, dropped, kMaxSnapshot4096, kMaxSnapshot4096 * 2, false );
		}
		CHECK( kept == 4096, "ARC-98 MAX_SNAPSHOT_ENTITIES (4096) keeps 4096" );
		CHECK( dropped == 104, "ARC-98 MAX_SNAPSHOT_ENTITIES (4096) counts 104 dropped" );
	}

	// 4. Rate limiter prints on frame 0, 20, 40 (with suppressed=0, 19, 19),
	//    and resets cleanly after a non-overflowing frame.
	{
		SV_SnapshotWarnState st;
		int printed = 0;
		int lastSuppressed = -1;
		for ( int frame = 0; frame < 45; frame++ ) {
			int sup = 0;
			if ( SV_SnapshotWarnShouldPrint( st, SV_SNAPSHOT_WARN_INTERVAL, &sup ) ) {
				printed++;
				lastSuppressed = sup;
				if ( frame == 0 ) {
					CHECK( sup == 0, "first warning has 0 suppressed" );
				} else {
					CHECK( sup == SV_SNAPSHOT_WARN_INTERVAL - 1, "subsequent warning reports N-1 suppressed" );
				}
			}
		}
		CHECK( printed == 3, "45 overflowing frames produce 3 warnings (frames 0, 20, 40)" );
		CHECK( lastSuppressed == 19, "last warning suppressed count is 19" );

		SV_SnapshotWarnReset( st );
		int sup = -1;
		CHECK( SV_SnapshotWarnShouldPrint( st, SV_SNAPSHOT_WARN_INTERVAL, &sup ) && sup == 0,
			"reset re-arms immediate warning with 0 suppressed" );
	}

	std::printf( "snapshot_overflow_test: %d checks, %d failures\n", checks, failures );
	return failures ? 1 : 0;
}
