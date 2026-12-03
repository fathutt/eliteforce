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

#ifndef DF3_FS_ATOMIC_RENAME_H
#define DF3_FS_ATOMIC_RENAME_H

#include <cstdio>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// Replace to_ospath with from_ospath atomically within the same volume,
// without unlinking to_ospath first. On failure, to_ospath is left intact.
inline bool FS_AtomicRenameOSPath( const char *from_ospath, const char *to_ospath ) {
#if defined(_WIN32)
	return MoveFileExA( from_ospath, to_ospath, MOVEFILE_REPLACE_EXISTING ) != 0;
#else
	return std::rename( from_ospath, to_ospath ) == 0;
#endif
}

#endif // DF3_FS_ATOMIC_RENAME_H
