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

#ifndef DF3_SV_SNAPSHOT_WARN_H
#define DF3_SV_SNAPSHOT_WARN_H

// ENG-09: Rate-limited snapshot overflow diagnostics and capacity accounting.

inline constexpr int SV_SNAPSHOT_WARN_INTERVAL = 20;

struct SV_SnapshotWarnState {
	int countdown = 0;
	int suppressed = 0;
};

inline void SV_SnapshotWarnReset( SV_SnapshotWarnState &st ) noexcept {
	st.countdown = 0;
	st.suppressed = 0;
}

inline bool SV_SnapshotWarnShouldPrint( SV_SnapshotWarnState &st, int interval, int *outSuppressed ) noexcept {
	if ( interval < 1 ) {
		interval = 1;
	}
	if ( st.countdown <= 0 ) {
		if ( outSuppressed ) {
			*outSuppressed = st.suppressed;
		}
		st.suppressed = 0;
		st.countdown = interval - 1;
		return true;
	}
	st.countdown--;
	st.suppressed++;
	if ( outSuppressed ) {
		*outSuppressed = 0;
	}
	return false;
}

// Mirrors SV_AddEntToSnapshot capacity checks while counting dropped entities.
inline bool SV_SnapshotTryAcceptEntity(
	int &numEntities,
	int &droppedEntities,
	int maxSnapshotEntities,
	int poolCapacity,
	bool oddSnapshot ) noexcept
{
	if ( numEntities >= maxSnapshotEntities ) {
		droppedEntities++;
		return false;
	}
	if ( oddSnapshot && poolCapacity > 0 && numEntities >= poolCapacity - 1 ) {
		droppedEntities++;
		return false;
	}
	numEntities++;
	return true;
}

// Even snapshots allow numEntities > poolCapacity while building, then
// SV_EmitPacketEntities clamps to poolCapacity; report the excess too.
inline int SV_SnapshotPoolExcess( int numEntities, int poolCapacity ) noexcept {
	if ( poolCapacity > 0 && numEntities > poolCapacity ) {
		return numEntities - poolCapacity;
	}
	return 0;
}

#endif // DF3_SV_SNAPSHOT_WARN_H
