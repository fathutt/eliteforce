/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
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

/*****************************************************************************
 * name:		files.cpp
 *
 * desc:		file code
 *
 *****************************************************************************/

#include "q_shared.h"
#include "qcommon.h"
#include "df_paths.h"
#include "fs_atomic_rename.h"
#include "fs_loose_path.h"
#include "jobs.h"
#include "preload_cache.h"
#include "zip_pack.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <vector>

#ifndef FINAL_BUILD
#include "../client/client.h"
#endif
#include <minizip/unzip.h>

// for rmdir and fsync/_commit
#if defined (_MSC_VER)
	#include <direct.h>
	#include <io.h>
#else
	#include <unistd.h>
#endif

#if defined(_WIN32)
#include <windows.h>
#endif

// QUAKE3 FILESYSTEM

/*static const uint32_t pak_checksums[] = {
	0u,
};

static const uint32_t bonuspak_checksum = 0u;*/

#define MAX_ZPATH			256
#define	MAX_SEARCH_PATHS	4096
#define MAX_FILEHASH_SIZE	1024

typedef struct fileInPack_s {
	char					*name;		// name of the file
	unsigned long			pos;		// file info position in zip
	unsigned long			len;		// uncompress file size
	struct	fileInPack_s*	next;		// next file in the hash
} fileInPack_t;

typedef struct pack_s {
	char			pakPathname[MAX_OSPATH];	// c:\jediacademy\gamedata\base
	char			pakFilename[MAX_OSPATH];	// c:\jediacademy\gamedata\base\assets0.pk3
	char			pakBasename[MAX_OSPATH];	// assets0
	char			pakGamename[MAX_OSPATH];	// base
	unzFile			handle;						// handle to zip file (legacy .pk3)
	df3::ZipPack	*zipPack;					// VFS-01/PKG-01: mmap or memory-backed .zip
	// Which open file handle is currently reading through 'handle', or 0 for
	// none. One zip handle carries one position, so it can serve one reader at
	// a time; see the note in FS_FOpenFileRead.
	fileHandle_t	sharedUser;
	int				checksum;					// regular checksum
	int				numfiles;					// number of files in pk3
	int				hashSize;					// hash table size (power of 2)
	fileInPack_t*	*hashTable;					// hash table
	fileInPack_t*	buildBuffer;				// buffer with the filenames etc.
} pack_t;

// WHAT IS ACTUALLY ON DISK UNDER A DIRECTORY SEARCH PATH - LOAD-06.
#define	FS_LOOSE_HASH_SIZE	4096		// power of two
#define	FS_LOOSE_MAX		262144		// past this the walk gave up

typedef struct looseFile_s {
	struct looseFile_s	*next;
	char				name[1];		// lower case, '/' separators
} looseFile_t;

typedef struct directory_s {
	char		path[MAX_OSPATH];		// c:\jediacademy\gamedata
	char		fullpath[MAX_OSPATH];	// c:\jediacademy\gamedata\base
	char		gamedir[MAX_OSPATH];	// base

	looseFile_t	**loose;				// NULL when this directory has no index
	int			looseCount;
	qboolean	looseComplete;			// false: consult the disk as before
} directory_t;

typedef struct searchpath_s {
	struct searchpath_s *next;

	pack_t		*pack;		// only one of pack / dir will be non NULL
	directory_t	*dir;
} searchpath_t;

static char		fs_gamedir[MAX_OSPATH];	// this will be a single file name with no separators
static cvar_t		*fs_debug;
static cvar_t		*fs_homepath;

#ifdef MACOS_X
// Also search the .app bundle for .pk3 files
static cvar_t          *fs_apppath;
#endif

static cvar_t		*fs_basepath;
static cvar_t		*fs_datapath;
static cvar_t		*fs_basegame;
static cvar_t		*fs_gamedirvar;
static cvar_t		*fs_dirbeforepak; //rww - when building search path, keep directories at top and insert pk3's under them
static cvar_t		*fs_embeddedAssets; // PKG-01: mount built-in assets.zip at lowest priority
static searchpath_t	*fs_searchpaths;

// PKG-01: Generated embedded assets.zip symbol (cmake/manifest.cmake + pack_zip.py).
extern "C" const uint8_t	df3_embedded_assets_zip[];
extern "C" const size_t		df3_embedded_assets_zip_size;
static int			fs_readCount;			// total bytes read
static int			fs_loadCount;			// total files read
static int			fs_packFiles = 0;		// total number of files in packs

typedef union qfile_gus {
	FILE*		o;
	unzFile		z;
} qfile_gut;

typedef struct qfile_us {
	qfile_gut	file;
	qboolean	unique;
} qfile_ut;

struct df3ZipCursor_t {
	const df3::ZipPack		*pack = nullptr;
	size_t					entryIdx = 0;
	size_t					pos = 0;
	std::vector<uint8_t>	inflated;
};

typedef struct fileHandleData_s {
	qfile_ut		handleFiles;
	df3ZipCursor_t	*zipCursor;
	qboolean		handleSync;
	qboolean		writeMode;
	qboolean		writeError;
	int				fileSize;
	int				zipFilePos;
	int				zipFileLen;
	qboolean		zipFile;
	char			name[MAX_ZPATH];
} fileHandleData_t;

// ENG-16: Dynamic file-handle table (slot 0 is reserved as the invalid handle sentinel).
static std::vector<fileHandleData_t>	fsh( 64 );

static int FS_HandleTableSize( void ) {
	if ( fsh.empty() ) {
		fsh.resize( 64 );
	}
	return (int)fsh.size();
}

// last valid game folder used
char lastValidBase[MAX_OSPATH];
char lastValidGame[MAX_OSPATH];

/* C99 defines __func__ */
#if __STDC_VERSION__ < 199901L
#  if __GNUC__ >= 2 || _MSC_VER >= 1300
#    define __func__ __FUNCTION__
#  else
#    define __func__ "(unknown)"
#  endif
#endif

/*
==============
FS_Initialized
==============
*/

qboolean FS_Initialized( void ) {
	return (qboolean)(fs_searchpaths != nullptr);
}

static void FS_AssertInitialised( void ) {
	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization\n" );
	}
}

/*
================
return a hash value for the filename
================
*/
static long FS_HashFileName( const char *fname, int hashSize ) {
	int		i;
	long	hash;
	char	letter;

	hash = 0;
	i = 0;
	while (fname[i] != '\0') {
		letter = tolower(fname[i]);
		if (letter =='.') break;				// don't include extension
		if (letter =='\\') letter = '/';		// damn path names
		if (letter == PATH_SEP) letter = '/';		// damn path names
		hash+=(long)(letter)*(i+119);
		i++;
	}
	hash = (hash ^ (hash >> 10) ^ (hash >> 20));
	hash &= (hashSize-1);
	return hash;
}

static fileHandle_t FS_HandleForFile(void) {
	const int cap = FS_HandleTableSize();
	for ( int i = 1 ; i < cap ; i++ ) {
		if ( !fsh[(size_t)i].zipFile && fsh[(size_t)i].handleFiles.file.o == nullptr ) {
			return i;
		}
		if ( fsh[(size_t)i].zipFile && fsh[(size_t)i].zipCursor == nullptr && fsh[(size_t)i].handleFiles.file.z == nullptr ) {
			return i;
		}
	}

	const int next = (int)fsh.size();
	fsh.emplace_back();
	Com_Memset( &fsh[(size_t)next], 0, sizeof( fileHandleData_t ) );
	return next;
}

static FILE	*FS_FileForHandle( fileHandle_t f ) {
	if ( f < 1 || f >= FS_HandleTableSize() ) {
		Com_Error( ERR_DROP, "FS_FileForHandle: out of range" );
	}
	if (fsh[f].zipFile == qtrue) {
		Com_Error( ERR_DROP, "FS_FileForHandle: can't get FILE on zip file" );
	}
	if ( ! fsh[f].handleFiles.file.o ) {
		Com_Error( ERR_DROP, "FS_FileForHandle: NULL" );
	}

	return fsh[f].handleFiles.file.o;
}

void	FS_ForceFlush( fileHandle_t f ) {
	FILE *file;

	file = FS_FileForHandle(f);
	setvbuf( file, nullptr, _IONBF, 0 );
}

/*
================
FS_fplength
================
*/

long FS_fplength(FILE *h)
{
	long		pos;
	long		end;

	pos = ftell(h);
	if ( pos == EOF )
		return EOF;

	fseek(h, 0, SEEK_END);
	end = ftell(h);
	fseek(h, pos, SEEK_SET);

	return end;
}

/*
================
FS_filelength

If this is called on a non-unique FILE (from a pak file),
it will return the size of the pak file, not the expected
size of the file.
================
*/
int FS_filelength( fileHandle_t f ) {
	FILE	*h;

	h = FS_FileForHandle(f);

	if(h == nullptr)
		return EOF;
	else
		return FS_fplength(h);
}

/*
====================
FS_ReplaceSeparators

Fix things up differently for win/unix/mac
====================
*/
void FS_ReplaceSeparators( char *path ) {
	char	*src = path;
	char	*dst = path;
	qboolean lastCharWasSep = qfalse;

	for ( ; *src ; src++ ) {
		if ( *src == '/' || *src == '\\' ) {
			if ( !lastCharWasSep ) {
				*dst++ = PATH_SEP;
				lastCharWasSep = qtrue;
			}
		} else {
			*dst++ = *src;
			lastCharWasSep = qfalse;
		}
	}
	*dst = '\0';
}

/*
===================
FS_BuildOSPath

Qpath may have either forward or backwards slashes
===================
*/
char *FS_BuildOSPath( const char *base, const char *game, const char *qpath ) {
	char	temp[MAX_OSPATH];
	static thread_local char ospath[4][MAX_OSPATH];
	static thread_local int toggle;

	int nextToggle = (toggle + 1)&3;	// allows four returns without clash (increased from 2 during fs_copyfiles 2 enhancement)
	toggle = nextToggle;

	if( !game || !game[0] ) {
		game = fs_gamedir;
	}

	Com_sprintf( temp, sizeof(temp), "/%s/%s", game, qpath );
	FS_ReplaceSeparators( temp );
	Com_sprintf( ospath[toggle], sizeof( ospath[0] ), "%s%s", base, temp );

	return ospath[toggle];
}

// How many loose files this run were only found after the name was folded to
// lower case. Reported by the "path" command, because a number that is not
// zero says the install on this machine is extracted rather than packed.
static std::atomic<int>	fs_caseFallbacks{ 0 };
static std::atomic<bool>	fs_caseFallbackReported{ false };
static std::atomic<int>	fs_locateGeneration{ 1 };
static std::shared_mutex	fs_locateMutex;

/*
================
FS_LowerQPath

Folds the game-relative part of a path to lower case. Writes out either way,
so the caller can use it without looking at the answer; returns whether
anything actually changed, which is the only cheap way to know that the
fallback below is worth an open at all.
================
*/
static qboolean FS_LowerQPath( const char *qpath, char *out, int outSize )
{
	qboolean	changed = qfalse;
	int			i;

	for ( i = 0; i < outSize - 1 && qpath[i] != '\0'; i++ )
	{
		if ( qpath[i] >= 'A' && qpath[i] <= 'Z' )
		{
			out[i] = qpath[i] - 'A' + 'a';
			changed = qtrue;
		}
		else
		{
			out[i] = qpath[i];
		}
	}
	out[i] = '\0';

	// A name that did not fit is a name we will not guess at.
	if ( qpath[i] != '\0' )
		return qfalse;

	return changed;
}

// THE LOOSE-FILE INDEX - LOAD-06
static cvar_t	*fs_looseIndex;
static int64_t	fs_looseBuildNs;
static int		fs_looseIndexed;
static std::atomic<int>	fs_looseSkipped{ 0 };		// opens that never reached the disk

static long FS_LooseHashKey( const char *key )
{
	long	hash = 0;
	int		i;

	for ( i = 0; key[i] != '\0'; i++ )
	{
		char c = key[i];

		if ( c >= 'A' && c <= 'Z' )
			c = c - 'A' + 'a';
		else if ( c == '\\' )
			c = '/';

		hash += (long)c * ( i + 119 );
	}

	return hash & ( FS_LOOSE_HASH_SIZE - 1 );
}

static qboolean FS_LooseKeyEqual( const char *indexed, const char *qpath )
{
	int	i;

	for ( i = 0; ; i++ )
	{
		char a = indexed[i];
		char b = qpath[i];

		if ( b >= 'A' && b <= 'Z' )
			b = b - 'A' + 'a';
		else if ( b == '\\' )
			b = '/';

		if ( a != b )
			return qfalse;
		if ( a == '\0' )
			return qtrue;
	}
}

// The name is stored already normalized (lowercase, '/' collapsed, './' stripped).
static void FS_LooseInsert( directory_t *dir, const char *relative )
{
	looseFile_t	*entry;
	long		hash;
	char		norm[MAX_OSPATH];
	size_t		len;

	if ( !dir->loose )
		return;
	if ( !FS_LooseNormalizePath( relative, norm, sizeof( norm ) ) || norm[0] == '\0' )
		return;

	len = strlen( norm );
	entry = (looseFile_t *)Z_Malloc( (int)( sizeof( looseFile_t ) + len ), TAG_FILESYS, qfalse );
	memcpy( entry->name, norm, len + 1 );

	hash = FS_LooseHashKey( entry->name );
	entry->next = dir->loose[hash];
	dir->loose[hash] = entry;
	dir->looseCount++;
}

/*
Is this name worth an fopen?

qtrue when the index says the file is there, when the index is incomplete, and
when there is no index at all - every uncertain answer is the old behaviour.
The ONLY case that skips the disk is a complete index that does not hold the
name.
*/
static qboolean FS_LooseMightHave( const directory_t *dir, const char *qpath )
{
	const looseFile_t	*entry;
	char				norm[MAX_OSPATH];

	if ( !dir->loose || !dir->looseComplete )
		return qtrue;
	if ( !FS_LooseNormalizePath( qpath, norm, sizeof( norm ) ) )
		return qtrue;

	for ( entry = dir->loose[ FS_LooseHashKey( norm ) ]; entry; entry = entry->next )
	{
		if ( FS_LooseKeyEqual( entry->name, norm ) )
			return qtrue;
	}

	fs_looseSkipped.fetch_add( 1, std::memory_order_relaxed );
	return qfalse;
}

#define FS_LOOSE_MAX_DEPTH	32

static void FS_LooseWalk( directory_t *dir, const char *osdir, const char *relative, int depth )
{
	char	**files, **subs;
	char	child[MAX_OSPATH];
	char	rel[MAX_OSPATH];
	int		count, i;

	if ( !dir->looseComplete )
		return;
	if ( depth > FS_LOOSE_MAX_DEPTH )
	{
		dir->looseComplete = qfalse;
		return;
	}

	files = Sys_ListFiles( osdir, nullptr, nullptr, &count, qfalse );
	for ( i = 0; i < count; i++ )
	{
		if ( dir->looseCount >= FS_LOOSE_MAX )
		{
			dir->looseComplete = qfalse;
			break;
		}

		if ( relative[0] )
			Com_sprintf( rel, sizeof( rel ), "%s/%s", relative, files[i] );
		else
			Q_strncpyz( rel, files[i], sizeof( rel ) );

		FS_LooseInsert( dir, rel );
	}
	if ( files )
		Sys_FreeFileList( files );

	if ( !dir->looseComplete )
		return;

	subs = Sys_ListFiles( osdir, "/", nullptr, &count, qfalse );
	for ( i = 0; i < count; i++ )
	{
		if ( !strcmp( subs[i], "." ) || !strcmp( subs[i], ".." ) )
			continue;

		Com_sprintf( child, sizeof( child ), "%s/%s", osdir, subs[i] );

		if ( relative[0] )
			Com_sprintf( rel, sizeof( rel ), "%s/%s", relative, subs[i] );
		else
			Q_strncpyz( rel, subs[i], sizeof( rel ) );

		FS_LooseWalk( dir, child, rel, depth + 1 );
	}
	if ( subs )
		Sys_FreeFileList( subs );
}

static void FS_BuildLooseIndex( directory_t *dir )
{
	const int64_t	started = Sys_Nanoseconds();

	if ( fs_looseIndex && !fs_looseIndex->integer )
		return;

	dir->loose = (looseFile_t **)Z_Malloc(
		FS_LOOSE_HASH_SIZE * (int)sizeof( looseFile_t * ), TAG_FILESYS, qtrue );
	dir->looseCount = 0;
	dir->looseComplete = qtrue;

	FS_LooseWalk( dir, dir->fullpath, "", 0 );

	fs_looseBuildNs += Sys_Nanoseconds() - started;
	fs_looseIndexed++;

	if ( !dir->looseComplete )
	{
		Com_Printf( "loose index: %s has more than %i files, so it is not "
			"indexed and lookups there go to the disk as before\n",
			dir->fullpath, FS_LOOSE_MAX );
	}
}

static void FS_FreeLooseIndex( directory_t *dir )
{
	int	i;

	if ( !dir->loose )
		return;

	for ( i = 0; i < FS_LOOSE_HASH_SIZE; i++ )
	{
		looseFile_t	*entry = dir->loose[i];

		while ( entry )
		{
			looseFile_t *next = entry->next;
			Z_Free( entry );
			entry = next;
		}
	}

	Z_Free( dir->loose );
	dir->loose = nullptr;
	dir->looseCount = 0;
	dir->looseComplete = qfalse;
}

/*
A file we have just written exists whether or not it was there when the index
was built, and the index must be a superset. Added to EVERY directory rather
than to the one it belongs to: a name in the wrong index costs one fopen, and
working out which search path a write landed in is the kind of arithmetic that
gets a file lost.
*/
static void FS_LooseRemember( const char *qpath )
{
	searchpath_t	*sp;

	if ( !qpath || !qpath[0] )
		return;

	std::unique_lock<std::shared_mutex> locateLock( fs_locateMutex );
	for ( sp = fs_searchpaths; sp; sp = sp->next )
	{
		if ( sp->dir && sp->dir->loose )
			FS_LooseInsert( sp->dir, qpath );
	}
}

/*
The same, for the one writer that only has an OS path.

FS_CopyFile takes two absolute paths - it is what fs_copyfiles uses to pull a
file off the CD path onto the local disk, and what both renames fall back to
when the rename itself fails. There is no qpath to hand, so the qpath is
recovered: a directory search path's fullpath is a prefix of anything written
under it, and what follows the prefix IS the relative name.

A destination that is under no search path is not our business and is skipped -
that is the common case, since FS_CopyFile is also used for files outside the
game directories entirely.
*/
static void FS_LooseRememberOSPath( const char *ospath )
{
	searchpath_t	*sp;

	if ( !ospath || !ospath[0] )
		return;

	std::unique_lock<std::shared_mutex> locateLock( fs_locateMutex );
	for ( sp = fs_searchpaths; sp; sp = sp->next )
	{
		const char	*tail;
		size_t		len;

		if ( !sp->dir || !sp->dir->loose )
			continue;

		len = strlen( sp->dir->fullpath );
		if ( len == 0 || Q_stricmpn( ospath, sp->dir->fullpath, (int)len ) )
			continue;

		tail = ospath + len;
		if ( *tail != '/' && *tail != '\\' )
			continue;
		while ( *tail == '/' || *tail == '\\' )
			tail++;

		if ( *tail && !FS_LooseMightHave( sp->dir, tail ) )
			FS_LooseInsert( sp->dir, tail );
	}
}

/*
================
FS_GetWatchDirs

Returns OS directories that dev hot reload (ENG-14) should watch:
platform assets/, data/shared, data/<active_game>, and optional mod dirs under
fs_basepath. Strictly excludes fs_homepath (user/ saves/logs/config) and
fs_cdpath (read-only retail layer).
================
*/
int FS_GetWatchDirs( char outDirs[][MAX_OSPATH], int maxDirs )
{
	int count = 0;

	if ( !outDirs || maxDirs <= 0 ) {
		return 0;
	}

	auto addIfDir = [&]( const char *dir ) {
		if ( !dir || !dir[0] || count >= maxDirs ) {
			return;
		}
		if ( !DF3_DirExists( dir ) ) {
			return;
		}
		for ( int i = 0; i < count; ++i ) {
			if ( !Q_stricmp( outDirs[i], dir ) ) {
				return;
			}
		}
		Q_strncpyz( outDirs[count], dir, MAX_OSPATH );
		++count;
	};

	if ( fs_basepath && fs_basepath->string[0] ) {
		char assetsDir[MAX_OSPATH];
		Com_sprintf( assetsDir, sizeof( assetsDir ), "%s%cassets", fs_basepath->string, PATH_SEP );
		addIfDir( assetsDir );

		// SHD-18: watch build-tree spirv/ alongside assets/ for live loose .spv hot reload.
		char spirvDir[MAX_OSPATH];
		Com_sprintf( spirvDir, sizeof( spirvDir ), "%s%cspirv", fs_basepath->string, PATH_SEP );
		addIfDir( spirvDir );
	}

	char dataRoot[MAX_OSPATH];
	if ( fs_datapath && fs_basepath &&
		 DF3_DataRootFor( fs_datapath->string, getenv( "DF3_DATA" ),
						  fs_basepath->string, dataRoot, sizeof( dataRoot ) ) &&
		 dataRoot[0] ) {
		char sharedDir[MAX_OSPATH];
		Com_sprintf( sharedDir, sizeof( sharedDir ), "%s%cshared", dataRoot, PATH_SEP );
		addIfDir( sharedDir );

		const char *gameId = Com_GameId();
		if ( Com_GameChosen() && gameId && gameId[0] ) {
			char gameDir[MAX_OSPATH];
			Com_sprintf( gameDir, sizeof( gameDir ), "%s%c%s", dataRoot, PATH_SEP, gameId );
			addIfDir( gameDir );
		}
	}

	if ( fs_basepath && fs_basepath->string[0] ) {
		const char *gameId = Com_GameId();
		if ( fs_basegame && fs_basegame->string[0] &&
			 ( !gameId || Q_stricmp( fs_basegame->string, gameId ) ) ) {
			char modDir[MAX_OSPATH];
			Com_sprintf( modDir, sizeof( modDir ), "%s%c%s",
						 fs_basepath->string, PATH_SEP, fs_basegame->string );
			addIfDir( modDir );
		}
		if ( fs_gamedirvar && fs_gamedirvar->string[0] &&
			 ( !gameId || Q_stricmp( fs_gamedirvar->string, gameId ) ) ) {
			char modDir[MAX_OSPATH];
			Com_sprintf( modDir, sizeof( modDir ), "%s%c%s",
						 fs_basepath->string, PATH_SEP, fs_gamedirvar->string );
			addIfDir( modDir );
		}
	}

	return count;
}

/*
================
FS_NotifyExternalFile

Updates the loose-file index on the main thread when an external tool creates
or replaces a file inside a watched directory, so newly created assets become
visible to FS_ReadFile / FS_LocateFile without a restart (ENG-14).
Deduplicates before inserting so repeated edits never leak zone memory.
================
*/
static qboolean FS_PathPrefixMatches( const char *path, const char *prefix, size_t prefixLen )
{
	for ( size_t i = 0; i < prefixLen; ++i ) {
		char a = path[i];
		char b = prefix[i];
		if ( a == '\0' ) {
			return qfalse;
		}
		if ( a == '\\' ) a = '/';
		if ( b == '\\' ) b = '/';
		if ( tolower( (unsigned char)a ) != tolower( (unsigned char)b ) ) {
			return qfalse;
		}
	}
	return qtrue;
}

void FS_NotifyExternalFile( const char *ospath, const char *qpath )
{
	qboolean matched = qfalse;
	std::unique_lock<std::shared_mutex> locateLock( fs_locateMutex );

	if ( ospath && ospath[0] ) {
		for ( searchpath_t *sp = fs_searchpaths; sp; sp = sp->next ) {
			if ( !sp->dir || !sp->dir->loose ) {
				continue;
			}
			const size_t len = strlen( sp->dir->fullpath );
			if ( len == 0 || !FS_PathPrefixMatches( ospath, sp->dir->fullpath, len ) ) {
				continue;
			}
			const char *tail = ospath + len;
			if ( *tail != '/' && *tail != '\\' ) {
				continue;
			}
			while ( *tail == '/' || *tail == '\\' ) {
				tail++;
			}
			if ( *tail ) {
				if ( !FS_LooseMightHave( sp->dir, tail ) ) {
					FS_LooseInsert( sp->dir, tail );
				}
				matched = qtrue;
			}
		}
	}

	// Fallback for symlinked watch roots (e.g. data/ -> external mount) where
	// canonical ospath may differ from sp->dir->fullpath.
	if ( !matched && qpath && qpath[0] ) {
		for ( searchpath_t *sp = fs_searchpaths; sp; sp = sp->next ) {
			if ( sp->dir && sp->dir->loose && !FS_LooseMightHave( sp->dir, qpath ) ) {
				FS_LooseInsert( sp->dir, qpath );
			}
		}
	}
}

/*
================
FS_RefreshLooseIndices

Rebuilds every loose-file directory index so files created on disk after
FS_Startup (before r_hotReload was enabled, or prior to devmap) become
immediately visible to FS_ReadFile / FS_LocateFile (BUG-5).
================
*/
void FS_RefreshLooseIndices( void )
{
	if ( fs_looseIndex && !fs_looseIndex->integer ) {
		return;
	}
	std::unique_lock<std::shared_mutex> locateLock( fs_locateMutex );
	for ( searchpath_t *sp = fs_searchpaths; sp; sp = sp->next ) {
		if ( !sp->dir || !sp->dir->fullpath[0] ) {
			continue;
		}
		if ( sp->dir->loose ) {
			FS_FreeLooseIndex( sp->dir );
		}
		FS_BuildLooseIndex( sp->dir );
	}
}

// FS_FOpenLoose
static FILE *FS_FOpenLoose( const char *base, const char *game, const char *qpath, char **usedPath )
{
	char		*ospath;
	char		lowerGame[MAX_OSPATH];
	char		lowerPath[MAX_OSPATH];
	qboolean	gameChanged, pathChanged;
	FILE		*f;

	ospath = FS_BuildOSPath( base, game, qpath );
	if ( usedPath )
		*usedPath = ospath;

	f = fopen( ospath, "rb" );
	if ( f )
		return f;

	// Both calls, every time: the second must not be short-circuited away,
	// or lowerPath is read uninitialised when only the game part changed.
	gameChanged = FS_LowerQPath( game ? game : "", lowerGame, sizeof( lowerGame ) );
	pathChanged = FS_LowerQPath( qpath, lowerPath, sizeof( lowerPath ) );

	if ( !gameChanged && !pathChanged )
		return nullptr;

	ospath = FS_BuildOSPath( base, ( game && game[0] ) ? lowerGame : game, lowerPath );

	f = fopen( ospath, "rb" );
	if ( !f )
		return nullptr;

	if ( usedPath )
		*usedPath = ospath;

	fs_caseFallbacks.fetch_add( 1, std::memory_order_relaxed );

	if ( !fs_caseFallbackReported.exchange( true, std::memory_order_relaxed ) )
	{
		Com_Printf( "\"%s\" was only found in lower case - this install is "
			"extracted, not packed; further ones are counted, not printed\n",
			qpath );
	}

	return f;
}

/*
============
FS_CreatePath

Creates any directories needed to store the given filename
============
*/
qboolean FS_CreatePath (char *OSPath) {
	char	*ofs;
	char	path[MAX_OSPATH];

	// make absolutely sure that it can't back up the path
	// FIXME: is c: allowed???
	if ( strstr( OSPath, ".." ) || strstr( OSPath, "::" ) ) {
		Com_Printf( "WARNING: refusing to create relative path \"%s\"\n", OSPath );
		return qtrue;
	}

	Q_strncpyz( path, OSPath, sizeof( path ) );
	FS_ReplaceSeparators( path );

	// Skip creation of the root directory as it will always be there
	ofs = strchr( path, PATH_SEP );
	if ( ofs ) {
		ofs++;
	}

	for (; ofs != nullptr && *ofs ; ofs++) {
		if (*ofs == PATH_SEP) {
			// create the directory
			*ofs = 0;
			if (!Sys_Mkdir (path)) {
				Com_Error( ERR_FATAL, "FS_CreatePath: failed to create path \"%s\"",
					path );
			}
			*ofs = PATH_SEP;
		}
	}
	return qfalse;
}

/*
=================
FS_CheckFilenameIsMutable

ERR_FATAL if trying to maniuplate a file with the platform library, or pk3 extension
=================
*/
static void FS_CheckFilenameIsMutable( const char *filename, const char *function )
{
	// Check if the filename ends with the library, or pk3 extension
	if( COM_CompareExtension( filename, DLL_EXT )
		|| COM_CompareExtension( filename, ".pk3" ) )
	{
		Com_Error( ERR_FATAL, "%s: Not allowed to manipulate '%s' due "
			"to %s extension", function, filename, COM_GetExtension( filename ) );
	}
}

/*
=================
FS_CopyFile

Copy a fully specified file from one place to another
=================
*/
// added extra param so behind-the-scenes copying in savegames doesn't clutter up the screen -slc
void FS_CopyFile( char *fromOSPath, char *toOSPath, qboolean qbSilent = qfalse );
void FS_CopyFile( char *fromOSPath, char *toOSPath, qboolean qbSilent ) {
	FILE	*f;
	int		len;
	byte	*buf;

	FS_CheckFilenameIsMutable( fromOSPath, __func__ );

	if ( !qbSilent )
		Com_Printf( "copy %s to %s\n", fromOSPath, toOSPath );

	f = fopen( fromOSPath, "rb" );
	if ( !f ) {
		return;
	}
	fseek (f, 0, SEEK_END);
	len = ftell (f);
	fseek (f, 0, SEEK_SET);

	if ( len == EOF )
	{
		fclose( f );
		if ( qbSilent )
			return;
		Com_Error( ERR_FATAL, "Bad file length in FS_CopyFile()" );
	}

	// we are using direct malloc instead of Z_Malloc here, so it
	// probably won't work on a mac... Its only for developers anyway...
	buf = (unsigned char *)malloc( len );
	if (fread( buf, 1, len, f ) != (size_t)len)
	{
		fclose( f );
		free ( buf );
		if ( qbSilent )
			return;
		Com_Error( ERR_FATAL, "Short read in FS_Copyfiles()\n" );
	}
	fclose( f );

	if( FS_CreatePath( toOSPath ) ) {
		free ( buf );
		return;
	}

	// The index has to be a superset of what is on disk, and this is the one
	// writer with no qpath to hand - LOAD-06. See FS_LooseRememberOSPath.
	FS_LooseRememberOSPath( toOSPath );

	f = fopen( toOSPath, "wb" );
	if ( !f ) {
		free ( buf );
		return;
	}
	if (fwrite( buf, 1, len, f ) != (size_t)len)
	{
		fclose( f );
		free ( buf );
		if ( qbSilent )
			return;
		Com_Error( ERR_FATAL, "Short write in FS_Copyfiles()\n" );
	}
	fclose( f );
	free( buf );
}

/*
===========
FS_Remove

===========
*/
void FS_Remove( const char *osPath ) {
	FS_CheckFilenameIsMutable( osPath, __func__ );

	remove( osPath );
}

/*
===========
FS_HomeRemove

===========
*/
void FS_HomeRemove( const char *homePath ) {
	FS_CheckFilenameIsMutable( homePath, __func__ );

	remove( FS_BuildOSPath( fs_homepath->string,
			fs_gamedir, homePath ) );
}

// The following functions with "UserGen" in them were added for savegame handling,
//	since outside functions aren't supposed to know about full paths/dirs

// "filename" is local to the current gamedir (eg "saves/blah.sav")
//
void FS_DeleteUserGenFile( const char *filename ) {
	FS_HomeRemove( filename );
}

// filenames are local (eg "saves/blah.sav")
//
// return: qtrue = OK
//
qboolean FS_MoveUserGenFile( const char *filename_src, const char *filename_dst ) {
	char			*from_ospath, *to_ospath;

	FS_AssertInitialised();

	from_ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, filename_src );
	to_ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, filename_dst );

	if ( fs_debug->integer ) {
		Com_Printf( "FS_MoveUserGenFile: %s --> %s\n", from_ospath, to_ospath );
	}

	FS_CheckFilenameIsMutable( to_ospath, __func__ );

	const qboolean ok = FS_AtomicRenameOSPath( from_ospath, to_ospath ) ? qtrue : qfalse;
	if ( ok ) {
		// The destination exists after this - LOAD-06.
		FS_LooseRemember( filename_dst );
	}
	return ok;
}

/*
===========
FS_Rmdir

Removes a directory, optionally deleting all files under it
===========
*/
void FS_Rmdir( const char *osPath, qboolean recursive ) {
	FS_CheckFilenameIsMutable( osPath, __func__ );

	if ( recursive ) {
		int numfiles;
		int i;
		char **filesToRemove = Sys_ListFiles( osPath, "", nullptr, &numfiles, qfalse );
		for ( i = 0; i < numfiles; i++ ) {
			char fileOsPath[MAX_OSPATH];
			Com_sprintf( fileOsPath, sizeof( fileOsPath ), "%s/%s", osPath, filesToRemove[i] );
			FS_Remove( fileOsPath );
		}
		FS_FreeFileList( filesToRemove );

		char **directoriesToRemove = Sys_ListFiles( osPath, "/", nullptr, &numfiles, qfalse );
		for ( i = 0; i < numfiles; i++ ) {
			if ( !Q_stricmp( directoriesToRemove[i], "." ) || !Q_stricmp( directoriesToRemove[i], ".." ) ) {
				continue;
			}
			char directoryOsPath[MAX_OSPATH];
			Com_sprintf( directoryOsPath, sizeof( directoryOsPath ), "%s/%s", osPath, directoriesToRemove[i] );
			FS_Rmdir( directoryOsPath, qtrue );
		}
		FS_FreeFileList( directoriesToRemove );
	}

	rmdir( osPath );
}

/*
===========
FS_HomeRmdir

Removes a directory, optionally deleting all files under it
===========
*/
void FS_HomeRmdir( const char *homePath, qboolean recursive ) {
	FS_CheckFilenameIsMutable( homePath, __func__ );

	FS_Rmdir( FS_BuildOSPath( fs_homepath->string,
					fs_gamedir, homePath ), recursive );
}

/*
================
FS_FileInPathExists

Tests if path and file exists
================
*/
qboolean FS_FileInPathExists(const char *testpath)
{
	FILE *filep;

	filep = fopen(testpath, "rb");

	if(filep)
	{
		fclose(filep);
		return qtrue;
	}

	return qfalse;
}

/*
================
FS_FileExists

Tests if the file exists in the current gamedir, this DOES NOT
search the paths.  This is to determine if opening a file to write
(which always goes into the current gamedir) will cause any overwrites.
NOTE TTimo: this goes with FS_FOpenFileWrite for opening the file afterwards
================
*/
qboolean FS_FileExists( const char *file )
{
	return FS_FileInPathExists(FS_BuildOSPath(fs_homepath->string, fs_gamedir, file));
}

/*
================
FS_SV_FileExists

Tests if the file exists
================
*/
qboolean FS_SV_FileExists( const char *file )
{
	char *testpath;

	testpath = FS_BuildOSPath( fs_homepath->string, file, "");
	testpath[strlen(testpath)-1] = '\0';

	return FS_FileInPathExists(testpath);
}

/*
===========
FS_SV_FOpenFileWrite

===========
*/
fileHandle_t FS_SV_FOpenFileWrite( const char *filename ) {
	char *ospath;
	fileHandle_t	f;

	FS_AssertInitialised();

	ospath = FS_BuildOSPath( fs_homepath->string, filename, "" );
	ospath[strlen(ospath)-1] = '\0';

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	if ( fs_debug->integer ) {
		Com_Printf( "FS_SV_FOpenFileWrite: %s\n", ospath );
	}

	FS_CheckFilenameIsMutable( ospath, __func__ );

	if( FS_CreatePath( ospath ) ) {
		return 0;
	}

	Com_DPrintf( "writing to: %s\n", ospath );
	fsh[f].handleFiles.file.o = fopen( ospath, "wb" );

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	// It exists now, so the index has to know - LOAD-06. An SV path is rooted
	// at the home directory rather than at a game directory, so this name does
	// not belong to any of them; it goes in anyway, because the index is a
	// superset and a name too many costs one open.
	FS_LooseRemember( filename );

	fsh[f].handleSync = qfalse;
	fsh[f].writeMode = qtrue;
	fsh[f].writeError = qfalse;
	if (!fsh[f].handleFiles.file.o) {
		fsh[f].writeMode = qfalse;
		f = 0;
	}
	return f;
}

/*
===========
FS_SV_FOpenFileRead
search for a file somewhere below the home path, base path or cd path
we search in that order, matching FS_SV_FOpenFileRead order
===========
*/
int FS_SV_FOpenFileRead( const char *filename, fileHandle_t *fp ) {
	char *ospath;
	fileHandle_t	f = 0;

	FS_AssertInitialised();

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	// search homepath
	ospath = FS_BuildOSPath( fs_homepath->string, filename, "" );
	// remove trailing slash
	ospath[strlen(ospath)-1] = '\0';

	if ( fs_debug->integer ) {
		Com_Printf( "FS_SV_FOpenFileRead (fs_homepath): %s\n", ospath );
	}

	fsh[f].handleFiles.file.o = fopen( ospath, "rb" );
	fsh[f].handleSync = qfalse;
	if (!fsh[f].handleFiles.file.o)
	{
		// NOTE TTimo on non *nix systems, fs_homepath == fs_basepath, might want to avoid
		if (Q_stricmp(fs_homepath->string,fs_basepath->string))
		{
			// search basepath
			ospath = FS_BuildOSPath( fs_basepath->string, filename, "" );
			ospath[strlen(ospath)-1] = '\0';

			if ( fs_debug->integer )
			{
				Com_Printf( "FS_SV_FOpenFileRead (fs_basepath): %s\n", ospath );
			}

			fsh[f].handleFiles.file.o = fopen( ospath, "rb" );
			fsh[f].handleSync = qfalse;
		}
	}

	if ( !fsh[f].handleFiles.file.o )
	{
		Com_Memset( &fsh[f], 0, sizeof( fsh[f] ) );
		f = 0;
	}

	*fp = f;
	if (f) {
		return FS_filelength(f);
	}
	return 0;
}

/*
===========
FS_SV_Rename

===========
*/
void FS_SV_Rename( const char *from, const char *to, qboolean safe ) {
	char			*from_ospath, *to_ospath;

	FS_AssertInitialised();

	from_ospath = FS_BuildOSPath( fs_homepath->string, from, "" );
	to_ospath = FS_BuildOSPath( fs_homepath->string, to, "" );
	from_ospath[strlen(from_ospath)-1] = '\0';
	to_ospath[strlen(to_ospath)-1] = '\0';

	if ( fs_debug->integer ) {
		Com_Printf( "FS_SV_Rename: %s --> %s\n", from_ospath, to_ospath );
	}

	if ( safe ) {
		FS_CheckFilenameIsMutable( to_ospath, __func__ );
	}

	// The destination exists after this - LOAD-06. An SV name is rooted at the
	// home directory rather than at a game directory, so it belongs to none of
	// the indexes; it goes into all of them, because a name too many costs one
	// open and a name missing costs a file.
	FS_LooseRemember( to );

	if ( !FS_AtomicRenameOSPath( from_ospath, to_ospath ) ) {
		// Failed, try copying it and deleting the original
		FS_CopyFile ( from_ospath, to_ospath );
		FS_Remove ( from_ospath );
	}
}

/*
===========
FS_Rename

===========
*/
void FS_Rename( const char *from, const char *to ) {
	char			*from_ospath, *to_ospath;

	FS_AssertInitialised();

	from_ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, from );
	to_ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, to );

	if ( fs_debug->integer ) {
		Com_Printf( "FS_Rename: %s --> %s\n", from_ospath, to_ospath );
	}

	FS_CheckFilenameIsMutable( to_ospath, __func__ );

	// ON WINDOWS THIS HAS TO BE MoveFileEx, AND UNTIL NOW IT WAS NOT - CFG-01.
	// The destination exists after this whichever branch runs - LOAD-06.
	FS_LooseRemember( to );

#if defined(_WIN32)
	if ( !MoveFileExA( from_ospath, to_ospath, MOVEFILE_REPLACE_EXISTING ) ) {
		// Still the old fallback, because a failure here is a real one -
		// a file held open by something else, or a path that has gone away -
		// and losing the new settings is worse than losing the guarantee.
		FS_CopyFile ( from_ospath, to_ospath );
		FS_Remove ( from_ospath );
	}
#else
	if (rename( from_ospath, to_ospath )) {
		// Failed, try copying it and deleting the original
		FS_CopyFile ( from_ospath, to_ospath );
		FS_Remove ( from_ospath );
	}
#endif
}

// FS_FCloseFile
qboolean FS_FCloseFileSync( fileHandle_t f, qboolean sync ) {
	qboolean ok = qtrue;

	FS_AssertInitialised();

	if ( f <= 0 || f >= FS_HandleTableSize() ) {
		return qfalse;
	}

	if (fsh[f].zipFile == qtrue) {
		if ( fsh[f].zipCursor ) {
			delete fsh[f].zipCursor;
			fsh[f].zipCursor = nullptr;
			Com_Memset( &fsh[f], 0, sizeof( fsh[f] ) );
			return qtrue;
		}
		unzCloseCurrentFile( fsh[f].handleFiles.file.z );
		if ( fsh[f].handleFiles.unique ) {
			unzClose( fsh[f].handleFiles.file.z );
		} else {
			searchpath_t *sp;

			for ( sp = fs_searchpaths ; sp ; sp = sp->next ) {
				if ( sp->pack && sp->pack->sharedUser == f
					&& sp->pack->handle == fsh[f].handleFiles.file.z ) {
					sp->pack->sharedUser = 0;
					break;
				}
			}
		}
		Com_Memset( &fsh[f], 0, sizeof( fsh[f] ) );
		return qtrue;
	}

	// we didn't find it as a pak, so close it as a unique file
	if ( fsh[f].handleFiles.file.o ) {
		FILE *fp = fsh[f].handleFiles.file.o;
		if ( fsh[f].writeError ) {
			ok = qfalse;
		}
		if ( fsh[f].writeMode ) {
			if ( fflush( fp ) != 0 ) {
				ok = qfalse;
			}
			if ( sync && ok ) {
#if defined(_WIN32)
				if ( _commit( _fileno( fp ) ) != 0 ) {
					ok = qfalse;
				}
#else
				if ( fsync( fileno( fp ) ) != 0 ) {
					ok = qfalse;
				}
#endif
			}
			if ( ferror( fp ) ) {
				ok = qfalse;
			}
		}
		if ( fclose( fp ) != 0 ) {
			ok = qfalse;
		}
	}
	Com_Memset( &fsh[f], 0, sizeof( fsh[f] ) );
	return ok;
}

void FS_FCloseFile( fileHandle_t f ) {
	FS_FCloseFileSync( f, qfalse );
}

/*
===========
FS_FOpenFileWrite

===========
*/
fileHandle_t FS_FOpenFileWrite( const char *filename, qboolean safe ) {
	char			*ospath;
	fileHandle_t	f;

	FS_AssertInitialised();

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, filename );

	if ( fs_debug->integer ) {
		Com_Printf( "FS_FOpenFileWrite: %s\n", ospath );
	}

	if ( safe ) {
		FS_CheckFilenameIsMutable( ospath, __func__ );
	}

	if( FS_CreatePath( ospath ) ) {
		return 0;
	}

	// enabling the following line causes a recursive function call loop
	// when running with +set logfile 1 +set developer 1
	//Com_DPrintf( "writing to: %s\n", ospath );
	fsh[f].handleFiles.file.o = fopen( ospath, "wb" );

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	// It exists now, so the index has to know - LOAD-06.
	FS_LooseRemember( filename );

	fsh[f].handleSync = qfalse;
	fsh[f].writeMode = qtrue;
	fsh[f].writeError = qfalse;
	if (!fsh[f].handleFiles.file.o) {
		fsh[f].writeMode = qfalse;
		f = 0;
	}
	return f;
}

/*
===========
FS_FOpenFileAppend

===========
*/
fileHandle_t FS_FOpenFileAppend( const char *filename ) {
	char			*ospath;
	fileHandle_t	f;

	FS_AssertInitialised();

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, filename );

	if ( fs_debug->integer ) {
		Com_Printf( "FS_FOpenFileAppend: %s\n", ospath );
	}

	FS_CheckFilenameIsMutable( ospath, __func__ );

	if( FS_CreatePath( ospath ) ) {
		return 0;
	}

	fsh[f].handleFiles.file.o = fopen( ospath, "ab" );

	// It exists now, so the index has to know - LOAD-06.
	FS_LooseRemember( filename );

	fsh[f].handleSync = qfalse;
	fsh[f].writeMode = qtrue;
	fsh[f].writeError = qfalse;
	if (!fsh[f].handleFiles.file.o) {
		fsh[f].writeMode = qfalse;
		f = 0;
	}
	return f;
}

/*
===========
FS_FilenameCompare

Ignore case and separator char distinctions
===========
*/
qboolean FS_FilenameCompare( const char *s1, const char *s2 ) {
	int		c1, c2;

	do {
		c1 = *s1++;
		c2 = *s2++;

		if (c1 >= 'a' && c1 <= 'z') {
			c1 -= ('a' - 'A');
		}
		if (c2 >= 'a' && c2 <= 'z') {
			c2 -= ('a' - 'A');
		}

		if ( c1 == '\\' || c1 == ':' ) {
			c1 = '/';
		}
		if ( c2 == '\\' || c2 == ':' ) {
			c2 = '/';
		}

		if (c1 != c2) {
			return qtrue;		// strings not equal
		}
	} while (c1);

	return qfalse;		// strings are equal
}

/*
===========
FS_IsExt

Return qtrue if ext matches file extension filename
===========
*/

qboolean FS_IsExt(const char *filename, const char *ext, int namelen)
{
	int extlen;

	extlen = (int)strlen(ext);

	if(extlen > namelen)
		return qfalse;

	filename += namelen - extlen;

	return (qboolean)!Q_stricmp(filename, ext);
}

/*
===========
FS_FOpenFileRead

Finds the file in the search path.
Returns filesize and an open FILE pointer.
Used for streaming data out of either a
separate file or a ZIP file.
===========
*/
extern qboolean		com_fullyInitialized;

// AND WHICH KIND OF SEARCH PATH THE MISSES ARE PAID TO - LOAD-06.
int64_t	fs_profLooseNs;
int		fs_profLooseTries;
int		fs_profPakWalks;
int		fs_profPakSteps;

long FS_FOpenFileRead( const char *filename, fileHandle_t *file, qboolean uniqueFILE ) {
	searchpath_t	*search;
	char			*netpath;
	pack_t			*pak;
	fileInPack_t	*pakFile;
	directory_t		*dir;
	long			hash;
	//unz_s			*zfi;
	//void			*temp;
	bool			isUserConfig = false;

	hash = 0;

	FS_AssertInitialised();

	if ( file == nullptr ) {
		Com_Error( ERR_FATAL, "FS_FOpenFileRead: NULL 'file' parameter passed\n" );
	}

	if ( !filename ) {
		Com_Error( ERR_FATAL, "FS_FOpenFileRead: NULL 'filename' parameter passed\n" );
	}

	// qpaths are not supposed to have a leading slash
	if ( filename[0] == '/' || filename[0] == '\\' ) {
		filename++;
	}

	// make absolutely sure that it can't back up the path.
	// The searchpaths do guarantee that something will always
	// be prepended, so we don't need to worry about "c:" or "//limbo"
	if ( strstr( filename, ".." ) || strstr( filename, "::" ) ) {
		*file = 0;
		return -1;
	}

	isUserConfig = !Q_stricmp( filename, "autoexec.cfg" ) || !Q_stricmp( filename, DF3_CONFIG_NAME );

	//
	// search through the path, one element at a time
	//

	*file = FS_HandleForFile();
	fsh[*file].handleFiles.unique = uniqueFILE;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
			//
			if ( search->pack ) {
				hash = FS_HashFileName(filename, search->pack->hashSize);
			}
			// is the element a pak file?
			if ( search->pack && search->pack->hashTable[hash] ) {
				// autoexec.cfg and config.cfg can only be loaded outside of pk3 files.
				if ( isUserConfig ) {
					continue;
				}

				// look through all the pak file elements
				pak = search->pack;
				pakFile = pak->hashTable[hash];
				fs_profPakWalks++;
				do {
					fs_profPakSteps++;
					// case and separator insensitive comparisons
					if ( !FS_FilenameCompare( pakFile->name, filename ) ) {
						// found it!
						if ( pak->zipPack ) {
							df3ZipCursor_t *cur = new df3ZipCursor_t();
							cur->pack = pak->zipPack;
							cur->entryIdx = (size_t)pakFile->pos;
							cur->pos = 0;
							const df3::ZipEntry &ze = pak->zipPack->Entry( cur->entryIdx );
							if ( !ze.IsStore() && ze.uncompSize > 0 ) {
								cur->inflated.resize( (size_t)ze.uncompSize );
								if ( !pak->zipPack->ReadEntry( cur->entryIdx, cur->inflated.data(), cur->inflated.size() ) ) {
									delete cur;
									Com_Error( ERR_FATAL, "FS_FOpenFileRead: failed to inflate %s from %s", filename, pak->pakFilename );
								}
							}
							fsh[*file].zipCursor = cur;
							fsh[*file].zipFile = qtrue;
							fsh[*file].zipFilePos = (int)pakFile->pos;
							fsh[*file].zipFileLen = (int)pakFile->len;
							Q_strncpyz( fsh[*file].name, filename, sizeof( fsh[*file].name ) );
							if ( fs_debug->integer ) {
								Com_Printf( "FS_FOpenFileRead: %s (found in '%s')\n",
									filename, pak->pakFilename );
							}
							return pakFile->len;
						}

						// A pack keeps one zip handle open and hands it out to readers that did
						// not ask for their own.
						const qboolean ownHandle =
							( uniqueFILE || pak->sharedUser != 0 ) ? qtrue : qfalse;

						if ( ownHandle ) {
							// open a new file on the pakfile
							fsh[*file].handleFiles.file.z = unzOpen (pak->pakFilename);
							if (fsh[*file].handleFiles.file.z == nullptr) {
								Com_Error (ERR_FATAL, "Couldn't open %s", pak->pakFilename);
							}
						} else {
							fsh[*file].handleFiles.file.z = pak->handle;
							pak->sharedUser = *file;
						}

						// 'unique' means this handle owns the zip handle and
						// has to close it, which is now a wider set than the
						// callers that asked for one.
						fsh[*file].handleFiles.unique = ownHandle;
						Q_strncpyz( fsh[*file].name, filename, sizeof( fsh[*file].name ) );
						fsh[*file].zipFile = qtrue;

						// set the file position in the zip file (also sets the current file info)
						unzSetOffset(fsh[*file].handleFiles.file.z, pakFile->pos);

						// open the file in the zip
						unzOpenCurrentFile(fsh[*file].handleFiles.file.z);

						fsh[*file].zipFilePos = pakFile->pos;
						fsh[*file].zipFileLen = pakFile->len;

						if ( fs_debug->integer ) {
							Com_Printf( "FS_FOpenFileRead: %s (found in '%s')\n",
								filename, pak->pakFilename );
						}
						return pakFile->len;
					}
					pakFile = pakFile->next;
				} while(pakFile != nullptr);
			} else if ( search->dir ) {
				// check a file in the directory tree

				dir = search->dir;

				// LOAD-06: the index answers "not here" without an fopen, and
				// says nothing at all in every other case - see
				// FS_LooseMightHave.
				if ( !FS_LooseMightHave( dir, filename ) ) {
					continue;
				}

				{
					const int64_t looseStart = Sys_Nanoseconds();

					fsh[*file].handleFiles.file.o = FS_FOpenLoose( dir->path, dir->gamedir, filename, &netpath );

					fs_profLooseNs += Sys_Nanoseconds() - looseStart;
					fs_profLooseTries++;
				}
				if ( !fsh[*file].handleFiles.file.o ) {
					continue;
				}

				Q_strncpyz( fsh[*file].name, filename, sizeof( fsh[*file].name ) );
				fsh[*file].zipFile = qfalse;
				if ( fs_debug->integer ) {
					Com_Printf( "FS_FOpenFileRead: %s (found in '%s%c%s')\n", filename,
						dir->path, PATH_SEP, dir->gamedir );
				}

				return FS_fplength(fsh[*file].handleFiles.file.o);
			}
		}

	Com_DPrintf ("Can't find %s\n", filename);
	*file = 0;
	return -1;
}

/*
=================
FS_Read

Properly handles partial reads
=================
*/
// And what "read" is made of. 244 ms of a 1066 ms load, moving 101.8 MB, is
// four hundred megabytes a second - which is inflate speed, not disk speed, and
// the retail data is now four real .pk3 files. Two questions and one of them
// decides whether there is anything to do at all: how much of it goes through
// unzReadCurrentFile rather than fread, and how many of those bytes were
// actually compressed rather than stored.
int64_t	fs_profReadPackNs;
int64_t	fs_profReadLooseNs;
int64_t	fs_profReadPackBytes;
int64_t	fs_profReadLooseBytes;

int FS_Read( void *buffer, int len, fileHandle_t f ) {
	int		block, remaining;
	int		read;
	byte	*buf;
	int		tries;

	FS_AssertInitialised();

	if ( !f ) {
		return 0;
	}

	buf = (byte *)buffer;
	fs_readCount += len;

	const int64_t readStarted = Sys_Nanoseconds();

	if (fsh[f].zipFile == qfalse) {
		remaining = len;
		tries = 0;
		while (remaining) {
			block = remaining;
			read = (int)fread (buf, 1, block, fsh[f].handleFiles.file.o);
			if (read == 0) {
				// we might have been trying to read from a CD, which
				// sometimes returns a 0 read on windows
				if (!tries) {
					tries = 1;
				} else {
					return len-remaining;	//Com_Error (ERR_FATAL, "FS_Read: 0 bytes read");
				}
			}

			if (read == -1) {
				Com_Error (ERR_FATAL, "FS_Read: -1 bytes read");
			}

			remaining -= read;
			buf += read;
		}
		fs_profReadLooseNs += Sys_Nanoseconds() - readStarted;
		fs_profReadLooseBytes += len;
		return len;
	} else if ( fsh[f].zipCursor ) {
		df3ZipCursor_t *cur = fsh[f].zipCursor;
		const df3::ZipEntry &ze = cur->pack->Entry( cur->entryIdx );
		size_t got = 0;
		if ( len > 0 && cur->pos < ze.uncompSize ) {
			if ( ze.IsStore() ) {
				cur->pack->ReadStoreSlice( cur->entryIdx, cur->pos, buffer, (size_t)len, &got );
			} else {
				const size_t avail = cur->inflated.size() - cur->pos;
				got = std::min( (size_t)len, avail );
				if ( got > 0 ) {
					memcpy( buffer, cur->inflated.data() + cur->pos, got );
				}
			}
			cur->pos += got;
		}
		fs_profReadPackNs += Sys_Nanoseconds() - readStarted;
		fs_profReadPackBytes += (int64_t)got;
		return (int)got;
	} else {
		const int got = unzReadCurrentFile(fsh[f].handleFiles.file.z, buffer, len);

		fs_profReadPackNs += Sys_Nanoseconds() - readStarted;
		fs_profReadPackBytes += ( got > 0 ) ? got : 0;
		return got;
	}
}

/*
=================
FS_Write

Properly handles partial writes
=================
*/
int FS_Write( const void *buffer, int len, fileHandle_t h ) {
	int		block, remaining;
	int		written;
	byte	*buf;
	int		tries;
	FILE	*f;

	FS_AssertInitialised();

	if ( !h ) {
		return 0;
	}

	f = FS_FileForHandle(h);
	buf = (byte *)buffer;

	fsh[h].writeMode = qtrue;
	remaining = len;
	tries = 0;
	while (remaining > 0) {
		block = remaining;
		const size_t n = fwrite( buf, 1, static_cast<size_t>( block ), f );
		written = static_cast<int>( n );
		if ( n == 0 ) {
			if ( ferror( f ) ) {
				fsh[h].writeError = qtrue;
				Com_Printf( "FS_Write: write error on %s\n", fsh[h].name );
				return 0;
			}
			if (!tries) {
				tries = 1;
			} else {
				fsh[h].writeError = qtrue;
				Com_Printf( "FS_Write: 0 bytes written on %s\n", fsh[h].name );
				return 0;
			}
		}

		remaining -= written;
		buf += written;
	}
	if ( fsh[h].handleSync ) {
		if ( fflush( f ) != 0 ) {
			fsh[h].writeError = qtrue;
		}
	}
	return len;
}

#define	MAXPRINTMSG	4096
void QDECL FS_Printf( fileHandle_t h, const char *fmt, ... ) {
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	va_start (argptr,fmt);
	Q_vsnprintf (msg, sizeof(msg), fmt, argptr);
	va_end (argptr);

	FS_Write(msg, (int)strlen(msg), h);
}

#define PK3_SEEK_BUFFER_SIZE 65536
/*
=================
FS_Seek

=================
*/
int FS_Seek( fileHandle_t f, long offset, int origin ) {
	int		_origin;

	FS_AssertInitialised();

	// Returns 0 on success and -1 on failure, on both paths. That was not true
	// until now: the branch below returned the offset it had been given, which
	// for a file inside a pk3 meant every seek to anywhere but the start
	// reported failure to a caller that checked, and a seek to a negative
	// offset reported a negative number. The disk branch returns fseek's own
	// 0-or-minus-one. Nothing in the tree looked at the result except the sound
	// codec, which is why this survived - and it is exactly what stopped music
	// after a couple of seconds, because music is the one thing streamed out of
	// a pk3 by a decoder that seeks.
	if (fsh[f].zipFile == qtrue) {
		if ( fsh[f].zipCursor ) {
			df3ZipCursor_t *cur = fsh[f].zipCursor;
			const size_t total = (size_t)cur->pack->Entry( cur->entryIdx ).uncompSize;
			long target = 0;
			switch ( origin ) {
				case FS_SEEK_SET: target = offset; break;
				case FS_SEEK_CUR: target = (long)cur->pos + offset; break;
				case FS_SEEK_END: target = (long)total + offset; break;
				default:
					Com_Error( ERR_FATAL, "Bad origin in FS_Seek" );
					return -1;
			}
			if ( target < 0 ) target = 0;
			if ( (size_t)target > total ) target = (long)total;
			cur->pos = (size_t)target;
			return 0;
		}
		//FIXME: this is really, really crappy
		//(but better than what was here before)
		byte	buffer[PK3_SEEK_BUFFER_SIZE];
		int		remainder;
		int		currentPosition = FS_FTell( f );

		// change negative offsets into FS_SEEK_SET
		if ( offset < 0 ) {
			switch( origin ) {
				case FS_SEEK_END:
					remainder = fsh[f].zipFileLen + offset;
					break;

				case FS_SEEK_CUR:
					remainder = currentPosition + offset;
					break;

				case FS_SEEK_SET:
				default:
					remainder = 0;
					break;
			}

			if ( remainder < 0 ) {
				remainder = 0;
			}

			origin = FS_SEEK_SET;
		} else {
			if ( origin == FS_SEEK_END ) {
				remainder = fsh[f].zipFileLen - currentPosition + offset;
			} else {
				remainder = offset;
			}
		}

		switch( origin ) {
			case FS_SEEK_SET:
				if ( remainder == currentPosition ) {
					return 0;
				}
				unzSetOffset(fsh[f].handleFiles.file.z, fsh[f].zipFilePos);
				unzOpenCurrentFile(fsh[f].handleFiles.file.z);
				//fallthrough

			case FS_SEEK_END:
			case FS_SEEK_CUR:
				while( remainder > PK3_SEEK_BUFFER_SIZE ) {
					FS_Read( buffer, PK3_SEEK_BUFFER_SIZE, f );
					remainder -= PK3_SEEK_BUFFER_SIZE;
				}
				FS_Read( buffer, remainder, f );
				return 0;

			default:
				Com_Error( ERR_FATAL, "Bad origin in FS_Seek" );
				return -1;
		}
	} else {
		FILE *file;
		file = FS_FileForHandle(f);
		switch( origin ) {
		case FS_SEEK_CUR:
			_origin = SEEK_CUR;
			break;
		case FS_SEEK_END:
			_origin = SEEK_END;
			break;
		case FS_SEEK_SET:
			_origin = SEEK_SET;
			break;
		default:
			_origin = SEEK_CUR;
			Com_Error( ERR_FATAL, "Bad origin in FS_Seek\n" );
			break;
		}

		return fseek( file, offset, _origin );
	}
}

/*
======================================================================================

CONVENIENCE FUNCTIONS FOR ENTIRE FILES

======================================================================================
*/

int	FS_FileIsInPAK(const char *filename, int *pChecksum ) {
	searchpath_t	*search;
	pack_t			*pak;
	fileInPack_t	*pakFile;
	long			hash = 0;

	FS_AssertInitialised();

	if ( !filename ) {
		Com_Error( ERR_FATAL, "FS_FOpenFileRead: NULL 'filename' parameter passed\n" );
	}

	// qpaths are not supposed to have a leading slash
	if ( filename[0] == '/' || filename[0] == '\\' ) {
		filename++;
	}

	// make absolutely sure that it can't back up the path.
	// The searchpaths do guarantee that something will always
	// be prepended, so we don't need to worry about "c:" or "//limbo"
	if ( strstr( filename, ".." ) || strstr( filename, "::" ) ) {
		return -1;
	}

	//
	// search through the path, one element at a time
	//

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		//
		if (search->pack) {
			hash = FS_HashFileName(filename, search->pack->hashSize);
		}
		// is the element a pak file?
		if ( search->pack && search->pack->hashTable[hash] ) {
			// look through all the pak file elements
			pak = search->pack;
			pakFile = pak->hashTable[hash];
			do {
				// case and separator insensitive comparisons
				if ( !FS_FilenameCompare( pakFile->name, filename ) ) {
					if ( pChecksum ) {
						*pChecksum = pak->checksum;
					}
					return 1;
				}
				pakFile = pakFile->next;
			} while(pakFile != nullptr);
		}
	}
	return -1;
}

/*
============
FS_ReadFile

Filename are relative to the quake search path
a null buffer will just return the file length without loading
============
*/
// WHERE THE TIME IN A FILE READ ACTUALLY GOES - LOAD-01.
int64_t	fs_profOpenNs;
int64_t	fs_profMissNs;
int64_t	fs_profAllocNs;
int64_t	fs_profReadNs;
int64_t	fs_profCloseNs;
int64_t	fs_profTotalNs;
int		fs_profFiles;
int		fs_profMisses;
int		fs_profBytes;

// AND WHAT THE MISSES ARE, because 14394 of them is ten times more than the one
// explanation anybody had.
typedef struct {
	const char	*ext;
	int			count;
	int64_t		ns;
} fsMissKind_t;

static fsMissKind_t	fs_profMissKind[] = {
	{ "tga", 0, 0 }, { "jpg", 0, 0 }, { "png", 0, 0 },
	{ "shader", 0, 0 }, { "skin", 0, 0 }, { "md3", 0, 0 }, { "glm", 0, 0 },
	{ "wav", 0, 0 }, { "mp3", 0, 0 }, { "cfg", 0, 0 }, { "efx", 0, 0 },
	{ "bsp", 0, 0 }, { "npc", 0, 0 }, { "sab", 0, 0 }, { "dat", 0, 0 },
	{ "menu", 0, 0 }, { "txt", 0, 0 }, { "rml", 0, 0 }, { "rcss", 0, 0 },
	{ "", 0, 0 },			// no extension at all
	{ nullptr, 0, 0 },			// everything else, and it is a real answer
};

static void FS_ProfileMiss( const char *qpath, int64_t ns )
{
	const char	*dot = strrchr( qpath, '.' );
	const char	*ext = ( dot != nullptr ) ? dot + 1 : "";
	int			i, other = 0;

	for ( i = 0; fs_profMissKind[i].ext != nullptr; i++ ) {
		if ( !Q_stricmp( fs_profMissKind[i].ext, ext ) ) {
			fs_profMissKind[i].count++;
			fs_profMissKind[i].ns += ns;
			return;
		}
		other = i + 1;
	}

	fs_profMissKind[other].count++;
	fs_profMissKind[other].ns += ns;
}

// IS ANY OF THIS READ TWICE?
#define FS_SEEN_SIZE	8192
static uint32_t	fs_profSeen[FS_SEEN_SIZE];
static int		fs_profRepeats;
static int64_t	fs_profRepeatBytes;

// And which ones. 279 files read again for 20.8 MB on t1_sour, and 31 files for
// 15.1 MB on t1_rail - the second shape is the interesting one, because thirty
// one names carrying fifteen megabytes means a handful of large files, not a
// long tail. A number cannot say which, so the worst offenders are kept by name.
#define FS_REPEAT_NAMES	16
static char		fs_profRepeatName[FS_REPEAT_NAMES][MAX_QPATH];
static int		fs_profRepeatCount[FS_REPEAT_NAMES];
static int64_t	fs_profRepeatSize[FS_REPEAT_NAMES];

static void FS_ProfileRepeatName( const char *qpath, long len )
{
	int	i, worst = 0;

	for ( i = 0; i < FS_REPEAT_NAMES; i++ ) {
		if ( fs_profRepeatName[i][0] == '\0' ) {
			Q_strncpyz( fs_profRepeatName[i], qpath, sizeof( fs_profRepeatName[i] ) );
			fs_profRepeatCount[i] = 1;
			fs_profRepeatSize[i] = len;
			return;
		}
		if ( !Q_stricmp( fs_profRepeatName[i], qpath ) ) {
			fs_profRepeatCount[i]++;
			fs_profRepeatSize[i] += len;
			return;
		}
		if ( fs_profRepeatSize[i] < fs_profRepeatSize[worst] ) {
			worst = i;
		}
	}

	// Full: the smallest entry gives way, so what survives is the largest
	// repeated reads rather than the first ones seen.
	if ( fs_profRepeatSize[worst] < len ) {
		Q_strncpyz( fs_profRepeatName[worst], qpath, sizeof( fs_profRepeatName[worst] ) );
		fs_profRepeatCount[worst] = 1;
		fs_profRepeatSize[worst] = len;
	}
}

static void FS_ProfileSeen( const char *qpath, long len )
{
	uint32_t	hash = 2166136261u;
	const char	*p;
	uint32_t	slot, probe;

	for ( p = qpath; *p; p++ ) {
		hash = ( hash ^ (uint32_t)(unsigned char)tolower( *p ) ) * 16777619u;
	}

	// Never zero: zero is the empty slot.
	if ( hash == 0 ) {
		hash = 1;
	}

	slot = hash & ( FS_SEEN_SIZE - 1 );

	for ( probe = 0; probe < 64; probe++ ) {
		const uint32_t at = ( slot + probe ) & ( FS_SEEN_SIZE - 1 );

		if ( fs_profSeen[at] == 0 ) {
			fs_profSeen[at] = hash;
			return;
		}
		if ( fs_profSeen[at] == hash ) {
			fs_profRepeats++;
			fs_profRepeatBytes += len;
			FS_ProfileRepeatName( qpath, len );
			return;
		}
	}

	// The ring is full along this run of probes. Not counted either way rather
	// than counted wrongly.
}

extern "C" long long	df3_unzDiskNs;
extern "C" long long	df3_unzInflateNs;
extern "C" long long	df3_unzCrcNs;
extern "C" long long	df3_unzCrcBytes;
extern "C" void			df3_unz_profile_reset( void );

void FS_ReadProfileReport( void )
{
	if ( fs_profFiles == 0 && fs_profMisses == 0 ) {
		return;
	}

	Com_Printf( "file reads: %i file(s), %i ms, %i.%01i MB; %i miss(es)\n",
		fs_profFiles, (int)( fs_profTotalNs / 1000000 ),
		fs_profBytes / 1048576, ( ( fs_profBytes % 1048576 ) * 10 ) / 1048576,
		fs_profMisses );

	Com_Printf( "  %-10s %5i ms\n", "search",  (int)( fs_profOpenNs / 1000000 ) );
	Com_Printf( "  %-10s %5i ms\n", "not found", (int)( fs_profMissNs / 1000000 ) );
	Com_Printf( "  %-10s %5i ms\n", "allocate", (int)( fs_profAllocNs / 1000000 ) );
	Com_Printf( "  %-10s %5i ms\n", "read",     (int)( fs_profReadNs / 1000000 ) );
	Com_Printf( "  %-10s %i file(s) read again, %i.%01i MB\n", "repeats",
		fs_profRepeats,
		(int)( fs_profRepeatBytes / 1048576 ),
		(int)( ( ( fs_profRepeatBytes % 1048576 ) * 10 ) / 1048576 ) );
	{
		int i;

		for ( i = 0; i < FS_REPEAT_NAMES; i++ ) {
			if ( fs_profRepeatName[i][0] == '\0' ) {
				continue;
			}
			Com_Printf( "    %5i KB over %i extra read(s)  %s\n",
				(int)( fs_profRepeatSize[i] / 1024 ), fs_profRepeatCount[i],
				fs_profRepeatName[i] );
		}
	}
	Com_Printf( "  %-10s %5i ms disk, %i ms inflate, %i ms crc32 over %i.%01i MB\n", "in the pack",
		(int)( df3_unzDiskNs / 1000000 ),
		(int)( df3_unzInflateNs / 1000000 ),
		(int)( df3_unzCrcNs / 1000000 ),
		(int)( df3_unzCrcBytes / 1048576 ),
		(int)( ( ( df3_unzCrcBytes % 1048576 ) * 10 ) / 1048576 ) );
	Com_Printf( "  %-10s %5i ms over %i.%01i MB in packs, %i ms over %i.%01i MB loose\n", "of which",
		(int)( fs_profReadPackNs / 1000000 ),
		(int)( fs_profReadPackBytes / 1048576 ),
		(int)( ( ( fs_profReadPackBytes % 1048576 ) * 10 ) / 1048576 ),
		(int)( fs_profReadLooseNs / 1000000 ),
		(int)( fs_profReadLooseBytes / 1048576 ),
		(int)( ( ( fs_profReadLooseBytes % 1048576 ) * 10 ) / 1048576 ) );
	Com_Printf( "  %-10s %5i ms\n", "close",    (int)( fs_profCloseNs / 1000000 ) );

	// AND WHICH KIND OF SEARCH PATH IT WAS PAID TO - LOAD-06. See the note
	// above fs_profLooseNs: an index over the loose files is only worth writing
	// if the loose opens are where the time is, and this line is what says so.
	// The census beside it is what such an index would have to cover.
	{
		searchpath_t	*sp;
		int				packs = 0, dirs = 0;

		for ( sp = fs_searchpaths ; sp ; sp = sp->next ) {
			if ( sp->pack ) {
				packs++;
			} else if ( sp->dir ) {
				dirs++;
			}
		}

		Com_Printf( "  %-10s %i pack(s), %i directory(ies)\n",
			"paths", packs, dirs );
		Com_Printf( "  %-10s %i open(s) that reached the disk, %i ms\n",
			"loose", fs_profLooseTries, (int)( fs_profLooseNs / 1000000 ) );

		// And what the index answered instead - LOAD-06. This line and the one
		// above it are the whole measurement: opens that happened against opens
		// that did not.
		{
			searchpath_t	*ip;
			int				indexed = 0, incomplete = 0;

			for ( ip = fs_searchpaths ; ip ; ip = ip->next ) {
				if ( ip->dir && ip->dir->loose ) {
					indexed += ip->dir->looseCount;
					if ( !ip->dir->looseComplete ) {
						incomplete++;
					}
				}
			}

			Com_Printf( "  %-10s %i open(s) the index answered; %i name(s) over "
				"%i director(ies), built in %i ms%s\n",
				"indexed", fs_looseSkipped.load( std::memory_order_relaxed ), indexed, fs_looseIndexed,
				(int)( fs_looseBuildNs / 1000000 ),
				incomplete ? " (one or more too big to index)" : "" );
		}
		Com_Printf( "  %-10s %i chain(s), %i name compare(s)\n",
			"in packs", fs_profPakWalks, fs_profPakSteps );
	}

	// And who the misses belong to. Printed only where there are some, and the
	// nameless row at the end is a real answer rather than a rounding: a name
	// with no extension at all is how a shader asks for a texture.
	{
		int	i;

		for ( i = 0; i < (int)ARRAY_LEN( fs_profMissKind ); i++ ) {
			if ( fs_profMissKind[i].count == 0 ) {
				continue;
			}

			Com_Printf( "    %-8s %6i miss(es), %4i ms\n",
				( fs_profMissKind[i].ext == nullptr ) ? "(other)" :
				( fs_profMissKind[i].ext[0] == '\0' ) ? "(none)" : fs_profMissKind[i].ext,
				fs_profMissKind[i].count, (int)( fs_profMissKind[i].ns / 1000000 ) );

			fs_profMissKind[i].count = 0;
			fs_profMissKind[i].ns = 0;
		}
	}

	fs_profOpenNs = 0;
	fs_profMissNs = 0;
	fs_profLooseNs = 0;
	fs_profLooseTries = 0;
	fs_looseSkipped.store( 0, std::memory_order_relaxed );
	fs_profPakWalks = 0;
	fs_profPakSteps = 0;
	fs_profAllocNs = 0;
	Com_Memset( fs_profSeen, 0, sizeof( fs_profSeen ) );
	Com_Memset( fs_profRepeatName, 0, sizeof( fs_profRepeatName ) );
	Com_Memset( fs_profRepeatCount, 0, sizeof( fs_profRepeatCount ) );
	Com_Memset( fs_profRepeatSize, 0, sizeof( fs_profRepeatSize ) );
	fs_profRepeats = 0;
	fs_profRepeatBytes = 0;
	df3_unz_profile_reset();
	fs_profReadNs = 0;
	fs_profReadPackNs = 0;
	fs_profReadLooseNs = 0;
	fs_profReadPackBytes = 0;
	fs_profReadLooseBytes = 0;
	fs_profCloseNs = 0;
	fs_profTotalNs = 0;
	fs_profFiles = 0;
	fs_profMisses = 0;
	fs_profBytes = 0;
}

/*
==============================================================================

A FILE READ SPLIT IN TWO - see the note above FS_LocateFile in qcommon.h.

==============================================================================
*/

// Bumped whenever fs_searchpaths changes. A location from an older set names a
// pack_t that may no longer exist, and a worker holding a zip handle on a pack
// that has been freed is the same fault one step further along.
static void FS_LocateInvalidate( void )
{
	fs_locateGeneration.fetch_add( 1, std::memory_order_release );
}

// Whether locating is on at all, as opposed to whether one particular name
// was found.
qboolean FS_LocateSupported( void )
{
	if ( !fs_searchpaths ) {
		return qfalse;
	}
	return qtrue;
}

qboolean FS_LocateFile( const char *qpath, df3FileLoc_t *loc )
{
	searchpath_t	*search;
	long			hash;

	if ( !qpath || !qpath[0] || !loc ) {
		return qfalse;
	}

	std::shared_lock<std::shared_mutex> locateLock( fs_locateMutex );
	if ( !fs_searchpaths ) {
		return qfalse;
	}

	Com_Memset( loc, 0, sizeof( *loc ) );

	if ( qpath[0] == '/' || qpath[0] == '\\' ) {
		qpath++;
	}

	// The same two refusals FS_FOpenFileRead makes, and for the same reasons.
	// Declining is always safe here: the caller falls back to FS_ReadFile.
	if ( strstr( qpath, ".." ) || strstr( qpath, "::" ) ) {
		return qfalse;
	}
	if ( !Q_stricmp( qpath, "autoexec.cfg" ) || !Q_stricmp( qpath, DF3_CONFIG_NAME ) ) {
		return qfalse;
	}

	for ( search = fs_searchpaths; search; search = search->next ) {
		if ( search->pack ) {
			pack_t			*pak = search->pack;
			fileInPack_t	*pakFile;

			hash = FS_HashFileName( qpath, pak->hashSize );
			if ( !pak->hashTable[hash] ) {
				continue;
			}

			for ( pakFile = pak->hashTable[hash]; pakFile; pakFile = pakFile->next ) {
				if ( !FS_FilenameCompare( pakFile->name, qpath ) ) {
					loc->pack = pak;
					loc->pos = pakFile->pos;
					loc->len = (int)pakFile->len;
					loc->generation = fs_locateGeneration.load( std::memory_order_relaxed );
					return qtrue;
				}
			}
		} else if ( search->dir ) {
			directory_t	*dir = search->dir;
			char		*netpath;
			FILE		*f;

			if ( !FS_LooseMightHave( dir, qpath ) ) {
				continue;
			}

			// The loose case has to open the file to know it is there, and then
			// closes it again: the point of locating is that the WORKER opens
			// its own. A loose read is 3 ms of a load against 151, so paying an
			// open twice here buys the uniform interface cheaply.
			f = FS_FOpenLoose( dir->path, dir->gamedir, qpath, &netpath );
			if ( !f ) {
				continue;
			}

			fseek( f, 0, SEEK_END );
			loc->len = (int)ftell( f );
			fclose( f );

			Q_strncpyz( loc->osPath, netpath, sizeof( loc->osPath ) );
			loc->pack = nullptr;
			loc->generation = fs_locateGeneration.load( std::memory_order_relaxed );
			return qtrue;
		}
	}

	return qfalse;
}

// One open zip handle per pack, per thread. unzOpen reads the end-of-directory
// record and nothing else - minizip walks entries lazily - so this is a few
// reads rather than a parse of ten thousand names, and it happens once per
// thread per pack for the life of a set of search paths.
#define FS_FETCH_ZIPS	16

struct fetchZip_t {
	const pack_t	*pack;
	unzFile			handle;
};

static thread_local fetchZip_t	fs_fetchZips[FS_FETCH_ZIPS];
static thread_local int			fs_fetchGeneration;

void FS_FetchThreadRelease( void )
{
	int i;

	for ( i = 0; i < FS_FETCH_ZIPS; i++ ) {
		if ( fs_fetchZips[i].handle ) {
			unzClose( fs_fetchZips[i].handle );
		}
		fs_fetchZips[i].handle = nullptr;
		fs_fetchZips[i].pack = nullptr;
	}
	fs_fetchGeneration = 0;
}

// CLOSED WHEN THE THREAD ENDS. Nothing called FS_FetchThreadRelease from a
// thread that was about to exit, so every decode worker took its open handles
// to the grave: LeakSanitizer reported unzOpenInternal <- FS_FetchZipFor on 35
// of 59 retail maps (FND-65, AUD-06). A thread_local with a destructor is the
// one place that runs on every thread's way out, whoever created the thread,
// so the release does not depend on each pool remembering to ask for it. It is
// touched in FS_FetchZipFor because a thread_local is only constructed - and
// its destructor only registered - in a thread that uses it.
struct fetchZipRelease_t {
	~fetchZipRelease_t() { FS_FetchThreadRelease(); }
};
static thread_local fetchZipRelease_t	fs_fetchZipRelease;

static unzFile FS_FetchZipFor( const pack_t *pack, int generation )
{
	int i, spare = -1;

	(void)&fs_fetchZipRelease;

	if ( fs_fetchGeneration != generation ) {
		FS_FetchThreadRelease();
		fs_fetchGeneration = generation;
	}

	for ( i = 0; i < FS_FETCH_ZIPS; i++ ) {
		if ( fs_fetchZips[i].pack == pack ) {
			return fs_fetchZips[i].handle;
		}
		if ( spare < 0 && fs_fetchZips[i].handle == nullptr ) {
			spare = i;
		}
	}

	if ( spare < 0 ) {
		// More packs than slots. Not an error and not silent: the caller falls
		// back to the main-thread read, which is what it did before this existed.
		return nullptr;
	}

	fs_fetchZips[spare].handle = unzOpen( pack->pakFilename );
	if ( !fs_fetchZips[spare].handle ) {
		return nullptr;
	}
	fs_fetchZips[spare].pack = pack;

	return fs_fetchZips[spare].handle;
}

int FS_FetchLocated( const df3FileLoc_t *loc, void *dst, int len )
{
	if ( !loc || !dst || len <= 0 ) {
		return -1;
	}

	std::shared_lock<std::shared_mutex> locateLock( fs_locateMutex );

	// A location from a previous set of search paths names a pack_t that may
	// have been freed. Refusing is the whole point of the counter.
	if ( loc->generation != fs_locateGeneration.load( std::memory_order_acquire ) ) {
		return -1;
	}

	if ( loc->pack ) {
		if ( loc->pack->zipPack ) {
			return loc->pack->zipPack->ReadEntry( (size_t)loc->pos, dst, (size_t)len ) ? len : -1;
		}

		unzFile	uf = FS_FetchZipFor( loc->pack, loc->generation );
		int		got;

		if ( !uf ) {
			return -1;
		}
		if ( unzSetOffset( uf, loc->pos ) != UNZ_OK ) {
			return -1;
		}
		if ( unzOpenCurrentFile( uf ) != UNZ_OK ) {
			return -1;
		}

		got = unzReadCurrentFile( uf, dst, (unsigned)len );
		unzCloseCurrentFile( uf );

		return got;
	}

	{
		FILE	*f = fopen( loc->osPath, "rb" );
		size_t	got;

		if ( !f ) {
			return -1;
		}
		got = fread( dst, 1, (size_t)len, f );
		fclose( f );

	return (int)got;
	}
}

bool FS_ReadBytes( const char *qpath, std::vector<uint8_t> &out )
{
	out.clear();
	df3FileLoc_t loc;
	if ( !FS_LocateFile( qpath, &loc ) || loc.len < 0 ) {
		return false;
	}
	if ( loc.len == 0 ) {
		return true;
	}
	out.resize( (size_t)loc.len );
	const int got = FS_FetchLocated( &loc, out.data(), loc.len );
	if ( got != loc.len ) {
		out.clear();
		return false;
	}
	return true;
}

void FS_ReadBytesBatch( df3ReadRequest_t *requests, unsigned count )
{
	if ( !requests || count == 0 ) {
		return;
	}
	if ( count == 1 ) {
		requests[0].ok = FS_ReadBytes( requests[0].qpath, requests[0].bytes );
		return;
	}

	df3Jobs::Counter done;
	df3Jobs::Dispatch(
		[]( void *user, unsigned idx ) noexcept {
			auto *reqs = static_cast<df3ReadRequest_t *>( user );
			reqs[idx].ok = FS_ReadBytes( reqs[idx].qpath, reqs[idx].bytes );
		},
		requests,
		count,
		1,
		&done );
	df3Jobs::Wait( &done );
}

// LOAD-08: Background next-map preload cache (level/<map>.dfw, light/<map>.dfl,
// level/<map>.dfnav, level/<map>.dfmap) via df3Jobs.
struct fsPreloadJob_t {
	std::string	qpath;
	int			generation = 0;
	bool		retain = false;
};

static df3::PreloadCache	fs_preloadCache;
static df3Jobs::Counter		fs_preloadCounter;
static std::mutex			fs_preloadJobMutex;
static fsPreloadJob_t		fs_preloadJobs[4];
static std::string			fs_preloadMapName;
static int					fs_preloadMapGen = -1;

void FS_PreloadClear( void )
{
	std::lock_guard<std::mutex> lock( fs_preloadJobMutex );
	df3Jobs::Wait( &fs_preloadCounter );
	fs_preloadMapName.clear();
	fs_preloadMapGen = -1;
	fs_preloadCache.Clear();
}

void FS_PreloadClearRetained( void )
{
	std::lock_guard<std::mutex> lock( fs_preloadJobMutex );
	df3Jobs::Wait( &fs_preloadCounter );
	fs_preloadMapName.clear();
	fs_preloadMapGen = -1;
	fs_preloadCache.ClearRetained();
}

void FS_PreloadMap( const char *mapName )
{
	if ( !mapName || !mapName[0] || !fs_searchpaths ) {
		return;
	}

	std::lock_guard<std::mutex> lock( fs_preloadJobMutex );
	const int gen = fs_locateGeneration.load( std::memory_order_acquire );
	// Avoid discarding an in-flight or completed preload for the exact same map
	// (e.g. cl_cin.cpp preloaded during transition cinematic before SV_SpawnServer).
	if ( !fs_preloadMapName.empty()
		 && !Q_stricmp( fs_preloadMapName.c_str(), mapName )
		 && fs_preloadMapGen == gen ) {
		return;
	}

	df3Jobs::Wait( &fs_preloadCounter );
	fs_preloadCache.Clear();
	fs_preloadMapName = mapName;
	fs_preloadMapGen = gen;

	const std::string name( mapName );
	fs_preloadJobs[0] = { "level/" + name + ".dfw", gen, true };
	fs_preloadJobs[1] = { "light/" + name + ".dfl", gen, false };
	fs_preloadJobs[2] = { "level/" + name + ".dfnav", gen, false };
	fs_preloadJobs[3] = { "level/" + name + ".dfmap", gen, false };

	df3Jobs::Dispatch(
		[]( void *user, unsigned idx ) noexcept {
			auto *jobs = static_cast<fsPreloadJob_t *>( user );
			const fsPreloadJob_t &j = jobs[idx];
			std::vector<uint8_t> bytes;
			if ( FS_ReadBytes( j.qpath.c_str(), bytes ) ) {
				fs_preloadCache.Put( j.qpath.c_str(), j.generation, std::move( bytes ), j.retain );
			}
		},
		fs_preloadJobs,
		4,
		1,
		&fs_preloadCounter );
}

long FS_ReadFile( const char *qpath, void **buffer ) {
	fileHandle_t	h;
	byte*			buf;
	long				len;
	int64_t			profStart, profMark;

	FS_AssertInitialised();

	if ( !qpath || !qpath[0] ) {
		Com_Error( ERR_FATAL, "FS_ReadFile with empty name\n" );
	}

	buf = nullptr;	// quiet compiler warning

	// A config is what the player's machine says about keys, sensitivity and
	// every archived cvar, and a replay has to get the recording machine's
	// answer, not its own - so with journal 2 a .cfg comes off the tape, and
	// with journal 1 it goes on it. Length -1 is a config that was not there.
	// Asking for the length alone is a look at the disk and stays one.
	const qboolean isConfig = ( buffer && com_journalDataFile && com_journal
		&& !Q_stricmp( COM_GetExtension( qpath ), "cfg" ) ) ? qtrue : qfalse;
	if ( isConfig && com_journal->integer == 2 ) {
		int le = 0;
		if ( FS_Read( &le, 4, com_journalDataFile ) != 4 ) {
			Com_Error( ERR_FATAL, "journal: journaldata.dat ended before %s", qpath );
		}
		len = LittleLong( le );
		if ( len < 0 ) {
			*buffer = nullptr;
			return -1;
		}
		buf = (byte*)Z_Malloc( len+1, TAG_FILESYS, qfalse );
		buf[len] = '\0';
		if ( FS_Read( buf, len, com_journalDataFile ) != len ) {
			Com_Error( ERR_FATAL, "journal: journaldata.dat ended inside %s", qpath );
		}
		*buffer = buf;
		return len;
	}

	profStart = Sys_Nanoseconds();
	profMark = profStart;

	// LOAD-08: Serve from background preload cache if this map asset was preloaded.
	if ( buffer && !isConfig ) {
		const int gen = fs_locateGeneration.load( std::memory_order_acquire );
		if ( df3Jobs::IsBusy( &fs_preloadCounter ) ) {
			// If this looks like a map asset, wait briefly so the in-flight worker populates cache.
			const char *ext = COM_GetExtension( qpath );
			if ( !Q_stricmp( ext, "dfw" ) || !Q_stricmp( ext, "dfl" )
				 || !Q_stricmp( ext, "dfnav" ) || !Q_stricmp( ext, "dfmap" ) ) {
				std::lock_guard<std::mutex> lock( fs_preloadJobMutex );
				df3Jobs::Wait( &fs_preloadCounter );
			}
		}
		std::vector<uint8_t> cached;
		if ( fs_preloadCache.Take( qpath, gen, cached ) ) {
			len = (long)cached.size();
			buf = (byte *)Z_Malloc( len + 1, TAG_FILESYS, qfalse );
			if ( len > 0 ) {
				memcpy( buf, cached.data(), (size_t)len );
			}
			buf[len] = '\0';
			*buffer = buf;
			fs_loadCount++;
			fs_profFiles++;
			fs_profBytes += (int)len;
			fs_profTotalNs += Sys_Nanoseconds() - profStart;
			return len;
		}
	}

	// look for it in the filesystem or pack files
	len = FS_FOpenFileRead( qpath, &h, qfalse );
	if ( h == 0 ) {
		// A name that is not there is charged separately, because two of every
		// three searches the renderer makes are exactly this and they are not
		// the same work as a search that succeeds.
		{
			const int64_t	missNs = Sys_Nanoseconds() - profMark;

			fs_profMissNs += missNs;
			fs_profMisses++;
			FS_ProfileMiss( qpath, missNs );
		}

		if ( isConfig && com_journal->integer == 1 ) {
			const int le = LittleLong( -1 );
			FS_Write( &le, 4, com_journalDataFile );
		}
		if ( buffer ) {
			*buffer = nullptr;
		}
		return -1;
	}

	fs_profOpenNs += Sys_Nanoseconds() - profMark;
	profMark = Sys_Nanoseconds();

	if ( !buffer ) {
		FS_FCloseFile( h);
		fs_profTotalNs += Sys_Nanoseconds() - profStart;
		return len;
	}

	fs_loadCount++;

	buf = (byte*)Z_Malloc( len+1, TAG_FILESYS, qfalse);
	buf[len]='\0';	// because we're not calling Z_Malloc with optional trailing 'bZeroIt' bool
	*buffer = buf;

	Z_Label(buf, qpath);

	fs_profAllocNs += Sys_Nanoseconds() - profMark;
	profMark = Sys_Nanoseconds();

	// PRECACE CHECKER!
#ifndef FINAL_BUILD
	if (com_sv_running && com_sv_running->integer && cls.state >= CA_ACTIVE) {	//com_cl_running
		if (strncmp(qpath,"menu/",5) ) {
			Com_DPrintf( S_COLOR_MAGENTA"FS_ReadFile: %s NOT PRECACHED!\n", qpath );
		}
	}
#endif

	FS_Read (buf, len, h);

	fs_profReadNs += Sys_Nanoseconds() - profMark;
	profMark = Sys_Nanoseconds();

	FS_ProfileSeen( qpath, len );

	// guarantee that it will have a trailing 0 for string operations
	buf[len] = 0;
	FS_FCloseFile( h );

	if ( isConfig && com_journal->integer == 1 ) {
		const int le = LittleLong( (int)len );
		FS_Write( &le, 4, com_journalDataFile );
		FS_Write( buf, (int)len, com_journalDataFile );
	}

	fs_profCloseNs += Sys_Nanoseconds() - profMark;
	fs_profTotalNs += Sys_Nanoseconds() - profStart;
	fs_profFiles++;
	fs_profBytes += (int)len;

	return len;
}

/*
=============
FS_FreeFile
=============
*/
void FS_FreeFile( void *buffer ) {
	FS_AssertInitialised();
	if ( !buffer ) {
		Com_Error( ERR_FATAL, "FS_FreeFile( NULL )" );
	}

	Z_Free( buffer );
}

/*
============
FS_WriteFile

Filename are reletive to the quake search path
============
*/
void FS_WriteFile( const char *qpath, const void *buffer, int size ) {
	fileHandle_t f;

	FS_AssertInitialised();

	if ( !qpath || !buffer ) {
		Com_Error( ERR_FATAL, "FS_WriteFile: NULL parameter" );
	}

	f = FS_FOpenFileWrite( qpath );
	if ( !f ) {
		Com_Printf( "Failed to open %s\n", qpath );
		return;
	}

	const int written = FS_Write( buffer, size, f );
	const qboolean closedOk = FS_FCloseFileSync( f, qfalse );
	if ( written != size || !closedOk ) {
		Com_Printf( "WARNING: FS_WriteFile: failed writing %s (%d/%d bytes)\n", qpath, written, size );
		FS_HomeRemove( qpath );
	}
}

/*
==========================================================================

ZIP FILE LOADING

==========================================================================
*/

/*
=================
FS_LoadZipFile

Creates a new pak_t in the search chain for the contents
of a zip file.
=================
*/
static pack_t *FS_LoadZipFile( const char *zipfile, const char *basename )
{
	fileInPack_t	*buildBuffer;
	pack_t			*pack;
	unzFile			uf;
	int				err;
	unz_global_info gi;
	char			filename_inzip[MAX_ZPATH];
	unz_file_info	file_info;
	int				len;
	size_t			i;
	long			hash;
	int				fs_numHeaderLongs;
	int				*fs_headerLongs;
	char			*namePtr;

	fs_numHeaderLongs = 0;

	uf = unzOpen(zipfile);
	err = unzGetGlobalInfo (uf,&gi);

	if (err != UNZ_OK)
		return nullptr;

	len = 0;
	unzGoToFirstFile(uf);
	for (i = 0; i < gi.number_entry; i++)
	{
		err = unzGetCurrentFileInfo(uf, &file_info, filename_inzip, sizeof(filename_inzip), nullptr, 0, nullptr, 0);
		if (err != UNZ_OK) {
			break;
		}
		len += (int)strlen(filename_inzip) + 1;
		unzGoToNextFile(uf);
	}

	buildBuffer = (struct fileInPack_s *)Z_Malloc( (gi.number_entry * sizeof( fileInPack_t )) + len, TAG_FILESYS, qtrue );
	namePtr = ((char *) buildBuffer) + gi.number_entry * sizeof( fileInPack_t );
	fs_headerLongs = (int *)Z_Malloc( gi.number_entry * sizeof(int), TAG_FILESYS, qtrue );

	// get the hash table size from the number of files in the zip
	// because lots of custom pk3 files have less than 32 or 64 files
	for (i = 1; i <= MAX_FILEHASH_SIZE; i <<= 1) {
		if (i > gi.number_entry) {
			break;
		}
	}

	pack = (pack_t *)Z_Malloc( sizeof( pack_t ) + i * sizeof(fileInPack_t *), TAG_FILESYS, qtrue );
	pack->hashSize = (int)i;
	pack->hashTable = (fileInPack_t **) (((char *) pack) + sizeof( pack_t ));
	for(int j = 0; j < pack->hashSize; j++) {
		pack->hashTable[j] = nullptr;
	}

	Q_strncpyz( pack->pakFilename, zipfile, sizeof( pack->pakFilename ) );
	Q_strncpyz( pack->pakBasename, basename, sizeof( pack->pakBasename ) );

	// strip .pk3 if needed
	if ( strlen( pack->pakBasename ) > 4 && !Q_stricmp( pack->pakBasename + strlen( pack->pakBasename ) - 4, ".pk3" ) ) {
		pack->pakBasename[strlen( pack->pakBasename ) - 4] = 0;
	}

	pack->handle = uf;
	pack->numfiles = gi.number_entry;
	unzGoToFirstFile(uf);

	for (i = 0; i < gi.number_entry; i++)
	{
		err = unzGetCurrentFileInfo(uf, &file_info, filename_inzip, sizeof(filename_inzip), nullptr, 0, nullptr, 0);
		if (err != UNZ_OK) {
			break;
		}
		if (file_info.uncompressed_size > 0) {
			fs_headerLongs[fs_numHeaderLongs++] = LittleLong(file_info.crc);
		}
		Q_strlwr( filename_inzip );
		hash = FS_HashFileName(filename_inzip, pack->hashSize);
		buildBuffer[i].name = namePtr;
		// namePtr is a bump pointer into one allocation sized by a prior pass;
		// the length below is what advances it, so it is also the size.
		{
			const size_t nameLen = strlen(filename_inzip) + 1;
			memcpy( buildBuffer[i].name, filename_inzip, nameLen );
			namePtr += nameLen;
		}
		// store the file position in the zip
		buildBuffer[i].pos = unzGetOffset(uf);
		buildBuffer[i].len = file_info.uncompressed_size;
		buildBuffer[i].next = pack->hashTable[hash];
		pack->hashTable[hash] = &buildBuffer[i];
		unzGoToNextFile(uf);
	}

	pack->checksum = Com_BlockChecksum( fs_headerLongs, sizeof(*fs_headerLongs) * fs_numHeaderLongs );
	pack->checksum = LittleLong( pack->checksum );

	Z_Free(fs_headerLongs);

	pack->buildBuffer = buildBuffer;
	return pack;
}

// VFS-01 / PKG-01: Build a pack_t backed by an mmap or memory-mapped df3::ZipPack.
static pack_t *FS_LoadZipPack( std::unique_ptr<df3::ZipPack> zp, const char *filename, const char *basename )
{
	if ( !zp || !zp->IsOpen() ) {
		return nullptr;
	}

	const size_t numEntries = zp->EntryCount();
	size_t nameBytes = 0;
	for ( size_t i = 0; i < numEntries; ++i ) {
		nameBytes += zp->Entry( i ).name.size() + 1;
	}

	fileInPack_t *buildBuffer = (fileInPack_t *)Z_Malloc( (int)( numEntries * sizeof( fileInPack_t ) + nameBytes ), TAG_FILESYS, qtrue );
	char *namePtr = ( (char *)buildBuffer ) + numEntries * sizeof( fileInPack_t );
	int *headerLongs = numEntries > 0 ? (int *)Z_Malloc( (int)( numEntries * sizeof( int ) ), TAG_FILESYS, qtrue ) : nullptr;
	int numHeaderLongs = 0;

	int hashSize = 1;
	for ( hashSize = 1; hashSize <= MAX_FILEHASH_SIZE; hashSize <<= 1 ) {
		if ( (size_t)hashSize > numEntries ) {
			break;
		}
	}

	pack_t *pack = (pack_t *)Z_Malloc( (int)( sizeof( pack_t ) + (size_t)hashSize * sizeof( fileInPack_t * ) ), TAG_FILESYS, qtrue );
	pack->hashSize = hashSize;
	pack->hashTable = (fileInPack_t **)( ( (char *)pack ) + sizeof( pack_t ) );
	for ( int j = 0; j < pack->hashSize; ++j ) {
		pack->hashTable[j] = nullptr;
	}

	Q_strncpyz( pack->pakFilename, filename, sizeof( pack->pakFilename ) );
	Q_strncpyz( pack->pakBasename, basename, sizeof( pack->pakBasename ) );
	const size_t blen = strlen( pack->pakBasename );
	if ( blen > 4 && ( !Q_stricmp( pack->pakBasename + blen - 4, ".zip" )
					   || !Q_stricmp( pack->pakBasename + blen - 4, ".pk3" ) ) ) {
		pack->pakBasename[blen - 4] = '\0';
	}

	pack->numfiles = (int)numEntries;
	for ( size_t i = 0; i < numEntries; ++i ) {
		const df3::ZipEntry &ze = zp->Entry( i );
		if ( ze.uncompSize > 0 && headerLongs ) {
			headerLongs[numHeaderLongs++] = LittleLong( (int)ze.crc32 );
		}
		const size_t nlen = ze.name.size() + 1;
		memcpy( namePtr, ze.name.c_str(), nlen );
		Q_strlwr( namePtr );
		const long hash = FS_HashFileName( namePtr, pack->hashSize );
		buildBuffer[i].name = namePtr;
		buildBuffer[i].pos = (unsigned long)i;
		buildBuffer[i].len = (unsigned long)ze.uncompSize;
		buildBuffer[i].next = pack->hashTable[hash];
		pack->hashTable[hash] = &buildBuffer[i];
		namePtr += nlen;
	}

	if ( headerLongs ) {
		pack->checksum = LittleLong( Com_BlockChecksum( headerLongs, (int)( sizeof( *headerLongs ) * numHeaderLongs ) ) );
		Z_Free( headerLongs );
	}
	pack->buildBuffer = buildBuffer;
	pack->zipPack = zp.release();
	return pack;
}

void FS_FreePak(pack_t *thepak)
{
	if ( thepak->zipPack ) {
		delete thepak->zipPack;
		thepak->zipPack = nullptr;
	} else if ( thepak->handle ) {
		unzClose(thepak->handle);
	}
	Z_Free(thepak->buildBuffer);
	Z_Free(thepak);
}

/*
=================================================================================

DIRECTORY SCANNING FUNCTIONS

=================================================================================
*/

#define	MAX_FOUND_FILES	0x1000

static int FS_ReturnPath( const char *zname, char *zpath, size_t zpathSize, int *depth ) {
	int len, at, newdep;

	newdep = 0;
	if ( zpath && zpathSize > 0 ) {
		zpath[0] = 0;
	}
	len = 0;
	at = 0;

	if ( !zname || !zpath || zpathSize == 0 ) {
		*depth = 0;
		return 0;
	}

	while(zname[at] != 0)
	{
		if (zname[at]=='/' || zname[at]=='\\') {
			len = at;
			newdep++;
		}
		at++;
	}
	const size_t copyLen = ( (size_t)len < zpathSize ) ? (size_t)len : ( zpathSize - 1 );
	Q_strncpyz(zpath, zname, (int)(copyLen + 1));
	zpath[copyLen] = 0;
	*depth = newdep;

	return len;
}

/*
==================
FS_AddFileToList
==================
*/
static int FS_AddFileToList( char *name, char *list[MAX_FOUND_FILES], int nfiles ) {
	int		i;

	if ( nfiles == MAX_FOUND_FILES - 1 ) {
		return nfiles;
	}
	for ( i = 0 ; i < nfiles ; i++ ) {
		if ( !Q_stricmp( name, list[i] ) ) {
			return nfiles;		// allready in list
		}
	}
	list[nfiles] = CopyString( name );
	nfiles++;

	return nfiles;
}

// FS_SortFileList
static void FS_SortFileList( char **list, int from, int to ) {
	int		i;

	for ( i = from + 1 ; i < to ; i++ ) {
		char	*hold = list[i];
		int		j = i - 1;

		while ( j >= from && Q_stricmp( list[j], hold ) > 0 ) {
			list[j + 1] = list[j];
			j--;
		}

		list[j + 1] = hold;
	}
}

/*
===============
FS_ListFilteredFiles

Returns a uniqued list of files that match the given criteria
from all search paths
===============
*/
char **FS_ListFilteredFiles( const char *path, const char *extension, char *filter, int *numfiles ) {
	int				nfiles;
	char			**listCopy;
	char			*list[MAX_FOUND_FILES];
	searchpath_t	*search;
	int				i;
	int				pathLength;
	int				extensionLength;
	int				length, pathDepth, temp;
	pack_t			*pak;
	fileInPack_t	*buildBuffer;
	char			zpath[MAX_ZPATH];

	FS_AssertInitialised();

	if ( !path ) {
		*numfiles = 0;
		return nullptr;
	}
	if ( !extension ) {
		extension = "";
	}

	pathLength = (int)strlen( path );
	if ( pathLength >= MAX_ZPATH ) {
		Com_Printf( S_COLOR_YELLOW "FS_ListFilteredFiles: path too long (%d >= %d)\n", pathLength, MAX_ZPATH );
		*numfiles = 0;
		return nullptr;
	}
	if ( pathLength > 0 && ( path[pathLength-1] == '\\' || path[pathLength-1] == '/' ) ) {
		pathLength--;
	}
	extensionLength = (int)strlen( extension );
	nfiles = 0;
	FS_ReturnPath(path, zpath, sizeof(zpath), &pathDepth);

	//
	// search through the path, one element at a time, adding to list
	//
	for (search = fs_searchpaths ; search ; search = search->next) {
		// WHERE THIS SEARCH PATH'S OWN ANSWER STARTS. Sorted on the way out of
		// the loop, so that each pk3 and each directory contributes its files
		// in name order while the order of the search paths themselves - which
		// is what says a mod beats base, and a loose file beats an archive -
		// is left exactly as it was.
		int blockStart = nfiles;

		// is the element a pak file?
		if (search->pack) {
			// look through all the pak file elements
			pak = search->pack;
			buildBuffer = pak->buildBuffer;
			for (i = 0; i < pak->numfiles; i++) {
				char	*name;
				int		zpathLen, depth;

				// check for directory match
				name = buildBuffer[i].name;
				//
				if (filter) {
					// case insensitive
					if (!Com_FilterPath( filter, name, qfalse ))
						continue;
					// unique the match
					nfiles = FS_AddFileToList( name, list, nfiles );
				}
				else {

					zpathLen = FS_ReturnPath(name, zpath, sizeof(zpath), &depth);

					if ( (depth-pathDepth)>2 || pathLength > zpathLen || Q_stricmpn( name, path, pathLength ) ) {
						continue;
					}

					// check for extension match
					length = (int)strlen( name );
					if ( length < extensionLength ) {
						continue;
					}

					if ( Q_stricmp( name + length - extensionLength, extension ) ) {
						continue;
					}
					// unique the match

					temp = pathLength;
					if (pathLength) {
						temp++;		// include the '/'
					}
					nfiles = FS_AddFileToList( name + temp, list, nfiles );
				}
			}
		} else if (search->dir) { // scan for files in the filesystem
			char	*netpath;
			int		numSysFiles;
			char	**sysFiles;
			char	*name;

			netpath = FS_BuildOSPath( search->dir->path, search->dir->gamedir, path );
			sysFiles = Sys_ListFiles( netpath, extension, filter, &numSysFiles, qfalse );
			for ( i = 0 ; i < numSysFiles ; i++ ) {
				// unique the match
				name = sysFiles[i];
				nfiles = FS_AddFileToList( name, list, nfiles );
			}
			Sys_FreeFileList( sysFiles );
		}

		FS_SortFileList( list, blockStart, nfiles );
	}

	// return a copy of the list
	*numfiles = nfiles;

	if ( !nfiles ) {
		return nullptr;
	}

	listCopy = (char **)Z_Malloc( ( nfiles + 1 ) * sizeof( *listCopy ), TAG_FILESYS, qfalse );
	for ( i = 0 ; i < nfiles ; i++ ) {
		listCopy[i] = list[i];
	}
	listCopy[i] = nullptr;

	return listCopy;
}

/*
=================
FS_ListFiles
=================
*/
char **FS_ListFiles( const char *path, const char *extension, int *numfiles ) {
	return FS_ListFilteredFiles( path, extension, nullptr, numfiles );
}

/*
=================
FS_ForEachLayerFile

Walk VFS search paths from lowest priority to highest, invoking callback for
each file in relDir with matching extension (non-recursive). This allows
key-level overlaying across assets/, data/shared/, data/<id>/, user/<id>/,
and mods (FMT-11 text/<lang>/<pack>.def).
=================
*/
void FS_ForEachLayerFile( const char *relDir, const char *extension, fsLayerFileCallback_t callback, void *ctx ) {
	if ( !relDir || !extension || !callback || !fs_searchpaths ) {
		return;
	}

	std::vector<searchpath_t *> layers;
	for ( searchpath_t *s = fs_searchpaths; s; s = s->next ) {
		layers.push_back( s );
	}

	const size_t extLen = strlen( extension );
	const size_t dirLen = strlen( relDir );
	std::set<std::string> seenDirs;

	for ( auto it = layers.rbegin(); it != layers.rend(); ++it ) {
		searchpath_t *search = *it;

		if ( search->dir ) {
			char *netpath = FS_BuildOSPath( search->dir->path, search->dir->gamedir, relDir );
			const std::string dirKey( netpath );
			if ( !seenDirs.insert( dirKey ).second ) {
				continue;
			}

			int numSysFiles = 0;
			char **sysFiles = Sys_ListFiles( netpath, extension, nullptr, &numSysFiles, qfalse );
			if ( numSysFiles > 1 ) {
				FS_SortFileList( sysFiles, 0, numSysFiles );
			}

			for ( int i = 0; i < numSysFiles; i++ ) {
				const char *fname = sysFiles[i];
				if ( !fname || !fname[0] ) {
					continue;
				}
				const size_t flen = strlen( fname );
				if ( flen <= extLen || Q_stricmp( fname + flen - extLen, extension ) != 0 ) {
					continue;
				}

				char fullPath[MAX_OSPATH];
				Com_sprintf( fullPath, sizeof( fullPath ), "%s%c%s", netpath, PATH_SEP, fname );
				FILE *fp = fopen( fullPath, "rb" );
				if ( !fp ) {
					continue;
				}
				fseek( fp, 0, SEEK_END );
				const long fsize = ftell( fp );
				fseek( fp, 0, SEEK_SET );
				std::string content;
				if ( fsize > 0 ) {
					content.resize( (size_t)fsize );
					const size_t nread = fread( &content[0], 1, (size_t)fsize, fp );
					content.resize( nread );
				}
				fclose( fp );

				std::string stem( fname, flen - extLen );
				std::string label;
				if ( search->dir->gamedir[0] ) {
					label = std::string( search->dir->gamedir ) + "/" + relDir + "/" + fname;
				} else {
					label = std::string( relDir ) + "/" + fname;
				}
				callback( label.c_str(), stem.c_str(), content.data(), (int)content.size(), ctx );
			}
			Sys_FreeFileList( sysFiles );
		} else if ( search->pack ) {
			pack_t *pak = search->pack;
			std::vector<fileInPack_t *> matched;
			for ( int i = 0; i < pak->numfiles; i++ ) {
				fileInPack_t *entry = &pak->buildBuffer[i];
				const char *name = entry->name;
				if ( !name ) {
					continue;
				}
				const size_t nlen = strlen( name );
				if ( dirLen > 0 ) {
					if ( nlen <= dirLen + 1 + extLen ) {
						continue;
					}
					if ( Q_stricmpn( name, relDir, (int)dirLen ) != 0 || name[dirLen] != '/' ) {
						continue;
					}
					if ( strchr( name + dirLen + 1, '/' ) != nullptr ) {
						continue;
					}
				} else if ( strchr( name, '/' ) != nullptr ) {
					continue;
				}
				if ( nlen <= extLen || Q_stricmp( name + nlen - extLen, extension ) != 0 ) {
					continue;
				}
				matched.push_back( entry );
			}

			if ( matched.empty() ) {
				continue;
			}
			std::sort( matched.begin(), matched.end(), []( const fileInPack_t *a, const fileInPack_t *b ) {
				return Q_stricmp( a->name, b->name ) < 0;
			} );

			if ( pak->zipPack ) {
				for ( fileInPack_t *entry : matched ) {
					std::string content;
					if ( entry->len > 0 ) {
						content.resize( (size_t)entry->len );
						if ( !pak->zipPack->ReadEntry( (size_t)entry->pos, &content[0], content.size() ) ) {
							content.clear();
						}
					}
					const char *fname = dirLen > 0 ? ( entry->name + dirLen + 1 ) : entry->name;
					const size_t flen = strlen( fname );
					std::string stem( fname, flen - extLen );
					std::string label = std::string( pak->pakBasename ) + ".zip:" + entry->name;
					callback( label.c_str(), stem.c_str(), content.data(), (int)content.size(), ctx );
				}
				continue;
			}

			unzFile uf = unzOpen( pak->pakFilename );
			if ( !uf ) {
				continue;
			}
			for ( fileInPack_t *entry : matched ) {
				if ( unzSetOffset64( uf, entry->pos ) != UNZ_OK ) {
					continue;
				}
				unz_file_info fileInfo;
				if ( unzGetCurrentFileInfo( uf, &fileInfo, nullptr, 0, nullptr, 0, nullptr, 0 ) != UNZ_OK ) {
					continue;
				}
				if ( unzOpenCurrentFile( uf ) != UNZ_OK ) {
					continue;
				}
				std::string content;
				if ( fileInfo.uncompressed_size > 0 ) {
					content.resize( (size_t)fileInfo.uncompressed_size );
					const int nread = unzReadCurrentFile( uf, &content[0], (unsigned int)fileInfo.uncompressed_size );
					if ( nread >= 0 ) {
						content.resize( (size_t)nread );
					} else {
						content.clear();
					}
				}
				unzCloseCurrentFile( uf );

				const char *fname = dirLen > 0 ? ( entry->name + dirLen + 1 ) : entry->name;
				const size_t flen = strlen( fname );
				std::string stem( fname, flen - extLen );
				std::string label = std::string( pak->pakBasename ) + ".pk3:" + entry->name;
				callback( label.c_str(), stem.c_str(), content.data(), (int)content.size(), ctx );
			}
			unzClose( uf );
		}
	}
}

/*
=================
FS_FreeFileList
=================
*/
void FS_FreeFileList( char **fileList ) {
	//rwwRMG - changed to fileList to not conflict with list type
	int		i;

	FS_AssertInitialised();

	if ( !fileList ) {
		return;
	}

	for ( i = 0 ; fileList[i] ; i++ ) {
		Z_Free( fileList[i] );
	}

	Z_Free( fileList );
}


/*
================
FS_GetFileList
================
*/
int	FS_GetFileList(  const char *path, const char *extension, char *listbuf, int bufsize ) {
	int		nFiles, i, nTotal, nLen;
	char **pFiles = nullptr;

	*listbuf = 0;
	nFiles = 0;
	nTotal = 0;

	pFiles = FS_ListFiles(path, extension, &nFiles);

	for (i =0; i < nFiles; i++) {
		nLen = (int)strlen(pFiles[i]) + 1;
		if (nTotal + nLen + 1 < bufsize) {
			memcpy(listbuf, pFiles[i], nLen);
			listbuf += nLen;
			nTotal += nLen;
		}
		else {
			nFiles = i;
			break;
		}
	}

	FS_FreeFileList(pFiles);

	return nFiles;
}


//============================================================================

/*
================
FS_Dir_f
================
*/
void FS_Dir_f( void ) {
	char	*path;
	const char	*extension;
	char	**dirnames;
	int		ndirs;
	int		i;

	if ( Cmd_Argc() < 2 || Cmd_Argc() > 3 ) {
		Com_Printf( "usage: dir <directory> [extension]\n" );
		return;
	}

	if ( Cmd_Argc() == 2 ) {
		path = Cmd_Argv( 1 );
		extension = "";
	} else {
		path = Cmd_Argv( 1 );
		extension = Cmd_Argv( 2 );
	}

	Com_Printf( "Directory of %s %s\n", path, extension );
	Com_Printf( "---------------\n" );

	dirnames = FS_ListFiles( path, extension, &ndirs );

	for ( i = 0; i < ndirs; i++ ) {
		Com_Printf( "%s\n", dirnames[i] );
	}
	FS_FreeFileList( dirnames );
}

/*
===========
FS_ConvertPath
===========
*/
void FS_ConvertPath( char *s ) {
	while (*s) {
		if ( *s == '\\' || *s == ':' ) {
			*s = '/';
		}
		s++;
	}
}

/*
===========
FS_PathCmp

Ignore case and separator char distinctions
===========
*/
int FS_PathCmp( const char *s1, const char *s2 ) {
	int		c1, c2;

	do {
		c1 = *s1++;
		c2 = *s2++;

		if (c1 >= 'a' && c1 <= 'z') {
			c1 -= ('a' - 'A');
		}
		if (c2 >= 'a' && c2 <= 'z') {
			c2 -= ('a' - 'A');
		}

		if ( c1 == '\\' || c1 == ':' ) {
			c1 = '/';
		}
		if ( c2 == '\\' || c2 == ':' ) {
			c2 = '/';
		}

		if (c1 < c2) {
			return -1;		// strings not equal
		}
		if (c1 > c2) {
			return 1;
		}
	} while (c1);

	return 0;		// strings are equal
}

/*
================
FS_SortFileList
================
*/
void FS_SortFileList(char **filelist, int numfiles) {
	int i, j, k, numsortedfiles;
	char **sortedlist;

	sortedlist = (char **)Z_Malloc( ( numfiles + 1 ) * sizeof( *sortedlist ), TAG_FILESYS, qtrue );
	sortedlist[0] = nullptr;
	numsortedfiles = 0;
	for (i = 0; i < numfiles; i++) {
		for (j = 0; j < numsortedfiles; j++) {
			if (FS_PathCmp(filelist[i], sortedlist[j]) < 0) {
				break;
			}
		}
		for (k = numsortedfiles; k > j; k--) {
			sortedlist[k] = sortedlist[k-1];
		}
		sortedlist[j] = filelist[i];
		numsortedfiles++;
	}
	Com_Memcpy(filelist, sortedlist, numfiles * sizeof( *filelist ) );
	Z_Free(sortedlist);
}

/*
================
FS_NewDir_f
================
*/
void FS_NewDir_f( void ) {
	char	*filter;
	char	**dirnames;
	int		ndirs;
	int		i;

	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: fdir <filter>\n" );
		Com_Printf( "example: fdir *t1*.bsp\n");
		return;
	}

	filter = Cmd_Argv( 1 );

	Com_Printf( "---------------\n" );

	dirnames = FS_ListFilteredFiles( "", "", filter, &ndirs );

	FS_SortFileList(dirnames, ndirs);

	for ( i = 0; i < ndirs; i++ ) {
		FS_ConvertPath(dirnames[i]);
		Com_Printf( "%s\n", dirnames[i] );
	}
	Com_Printf( "%d files listed\n", ndirs );
	FS_FreeFileList( dirnames );
}

/*
============
FS_Path_f

============
*/
void FS_Path_f( void ) {
	searchpath_t	*s;
	int				i;

	Com_Printf ("Current search path:\n");
	for (s = fs_searchpaths; s; s = s->next) {
		if (s->pack) {
			Com_Printf ("%s (%i files)\n", s->pack->pakFilename, s->pack->numfiles);
		} else {
			Com_Printf ("%s%c%s\n", s->dir->path, PATH_SEP, s->dir->gamedir );
		}
	}

	const int caseFallbacks = fs_caseFallbacks.load( std::memory_order_relaxed );
	if ( caseFallbacks ) {
		Com_Printf( "\n%i loose file(s) were only found in lower case\n", caseFallbacks );
	}

	Com_Printf( "\n" );
	for ( i = 1 ; i < FS_HandleTableSize() ; i++ ) {
		if ( fsh[i].handleFiles.file.o ) {
			Com_Printf( "handle %i: %s\n", i, fsh[i].name );
		}
	}
}

/*
============
FS_TouchFile_f

The only purpose of this function is to allow game script files to copy
arbitrary files furing an "fs_copyfiles 1" run.
============
*/
void FS_TouchFile_f( void ) {
	fileHandle_t	f;

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "Usage: touchFile <file>\n" );
		return;
	}

	FS_FOpenFileRead( Cmd_Argv( 1 ), &f, qfalse );
	if ( f ) {
		FS_FCloseFile( f );
	}
}

/*
============
FS_Which_f
============
*/
void FS_Which_f( void ) {
	searchpath_t	*search;
	char		*filename;

	filename = Cmd_Argv(1);

	if ( !filename[0] ) {
		Com_Printf( "Usage: which <file>\n" );
		return;
	}

	// qpaths are not supposed to have a leading slash
	if ( filename[0] == '/' || filename[0] == '\\' ) {
		filename++;
	}

	// make absolutely sure that it can't back up the path.
	// The searchpaths do guarantee that something will always
	// be prepended, so we don't need to worry about "c:" or "//limbo"
	if ( strstr( filename, ".." ) || strstr( filename, "::" ) ) {
		return;
	}

	// just wants to see if file is there
	for ( search=fs_searchpaths; search; search=search->next ) {
		if ( search->pack ) {
			long hash = FS_HashFileName( filename, search->pack->hashSize );

			// is the element a pak file?
			if ( search->pack->hashTable[hash]) {
				// look through all the pak file elements
				pack_t* pak = search->pack;
				fileInPack_t* pakFile = pak->hashTable[hash];

				do {
					// case and separator insensitive comparisons
					if ( !FS_FilenameCompare( pakFile->name, filename ) ) {
						// found it!
						Com_Printf( "File \"%s\" found in \"%s\"\n", filename, pak->pakFilename );
						return;
					}

					pakFile = pakFile->next;
				} while ( pakFile != nullptr );
			}
		} else if (search->dir) {
			directory_t* dir = search->dir;

			FILE* filep = FS_FOpenLoose( dir->path, dir->gamedir, filename, nullptr );

			if ( filep ) {
				fclose( filep );

				char buf[MAX_OSPATH];
				Com_sprintf( buf, sizeof( buf ), "%s%c%s", dir->path, PATH_SEP, dir->gamedir );
				FS_ReplaceSeparators( buf );
				Com_Printf( "File \"%s\" found at \"%s\"\n", filename, buf );
				return;
			}
		}
	}

	Com_Printf( "File not found: \"%s\"\n", filename );
}

/*
============
FS_Restart_f
============
*/
static qboolean FS_HandleIsOpen( const fileHandleData_t &handle ) {
	return (qboolean)( handle.zipFile
		? ( handle.zipCursor != nullptr || handle.handleFiles.file.z != nullptr )
		: ( handle.handleFiles.file.o != nullptr ) );
}

static qboolean FS_CanRestartInPlace( void ) {
	int i;
	for ( i = 1; i < FS_HandleTableSize(); i++ ) {
		// If we have an active filehandle for a module that references a zip file we cannot restart.
		if ( FS_HandleIsOpen( fsh[i] ) ) {
			if ( fsh[i].zipFile ) return qfalse;
		}
	}
	return qtrue;
}
static void FS_Restart_f( void ) {
	if ( !FS_CanRestartInPlace() ) {
		Com_Printf( "^3WARNING: Cannot restart file system due to active file handles for pk3 files inside of modules.\n" );
		return;
	}
	FS_Restart( qtrue );
}

//===========================================================================

static int QDECL paksort( const void *a, const void *b ) {
	char	*aa, *bb;

	aa = *(char **)a;
	bb = *(char **)b;

	return FS_PathCmp( aa, bb );
}

/*
================
FS_AddGameDirectory

Sets fs_gamedir, adds the directory to the head of the path,
then loads the zip headers
================
*/
static void FS_AddGameDirectory( const char *path, const char *dir ) {
	searchpath_t	*sp;
	int				i;
	searchpath_t	*search;
	searchpath_t	*thedir;
	pack_t			*pak;
	char			curpath[MAX_OSPATH + 1], *pakfile;
	int				numfiles;
	char			**pakfiles;

	// this fixes the case where fs_basepath is the same as fs_cdpath
	// which happens on full installs
	for ( sp = fs_searchpaths ; sp ; sp = sp->next ) {
		// TODO Sys_PathCmp SDL-Port will contain this for SP as well
		// Should be Sys_PathCmp(sp->dir->path, path)
		if ( sp->dir && !Q_stricmp(sp->dir->path, path) && !Q_stricmp(sp->dir->gamedir, dir)) {
			return;			// we've already got this one
		}
	}

	Q_strncpyz( fs_gamedir, dir, sizeof( fs_gamedir ) );

	// find all pak files in this directory
	Q_strncpyz(curpath, FS_BuildOSPath(path, dir, ""), sizeof(curpath));
	curpath[strlen(curpath) - 1] = '\0';	// strip the trailing slash

	//
	// add the directory to the search path
	//
	search = (struct searchpath_s *)Z_Malloc (sizeof(searchpath_t), TAG_FILESYS, qtrue);
	search->dir = (directory_t *)Z_Malloc( sizeof( *search->dir ), TAG_FILESYS, qtrue );

	Q_strncpyz( search->dir->path, path, sizeof( search->dir->path ) );
	Q_strncpyz( search->dir->fullpath, curpath, sizeof( search->dir->fullpath ) );
	Q_strncpyz( search->dir->gamedir, dir, sizeof( search->dir->gamedir ) );

	// What is on disk under it, once, so that a miss costs a hash rather than a
	// failing open - LOAD-06. Before the search path is linked in, because
	// FS_LooseRemember walks the list and this one has nothing to remember yet.
	FS_BuildLooseIndex( search->dir );

	search->next = fs_searchpaths;
	fs_searchpaths = search;

	thedir = search;

	// VFS-01: Mount 4096-aligned .zip archives via mmap ZipPack, plus legacy .pk3.
	const char *pakExts[2] = { ".zip", ".pk3" };
	for ( int extIdx = 0; extIdx < 2; extIdx++ ) {
		pakfiles = Sys_ListFiles( curpath, pakExts[extIdx], nullptr, &numfiles, qfalse );

		if ( numfiles > 1 ) {
			qsort( pakfiles, numfiles, sizeof(char*), paksort );
		}

		for ( i = 0 ; i < numfiles ; i++ ) {
			pakfile = FS_BuildOSPath( path, dir, pakfiles[i] );
			if ( extIdx == 0 ) {
				auto zp = std::make_unique<df3::ZipPack>();
				std::string err;
				if ( !zp->OpenFile( pakfile, err ) ) {
					Com_DPrintf( "FS_AddGameDirectory: skipping %s (%s)\n", pakfile, err.c_str() );
					continue;
				}
				pak = FS_LoadZipPack( std::move( zp ), pakfile, pakfiles[i] );
			} else {
				pak = FS_LoadZipFile( pakfile, pakfiles[i] );
			}
			if ( pak == nullptr )
				continue;
			Q_strncpyz(pak->pakPathname, curpath, sizeof(pak->pakPathname));
			Q_strncpyz(pak->pakGamename, dir, sizeof(pak->pakGamename));

			fs_packFiles += pak->numfiles;

			search = (searchpath_s *)Z_Malloc (sizeof(searchpath_t), TAG_FILESYS, qtrue);
			search->pack = pak;

			if (fs_dirbeforepak && fs_dirbeforepak->integer && thedir)
			{
				searchpath_t *oldnext = thedir->next;
				thedir->next = search;

				while (oldnext)
				{
					search->next = oldnext;
					search = search->next;
					oldnext = oldnext->next;
				}
			}
			else
			{
				search->next = fs_searchpaths;
				fs_searchpaths = search;
			}
		}

		Sys_FreeFileList( pakfiles );
	}
}

/*
================
FS_CheckDirTraversal

Check whether the string contains stuff like "../" to prevent directory traversal bugs
and return qtrue if it does.
================
*/

qboolean FS_CheckDirTraversal(const char *checkdir)
{
	if(strstr(checkdir, "../") || strstr(checkdir, "..\\"))
		return qtrue;

	return qfalse;
}

/*
================
FS_Shutdown

Frees all resources and closes all files
================
*/
void FS_Shutdown( qboolean keepModuleFiles ) {
	searchpath_t	*p, *next;
	int	i;

	if ( !keepModuleFiles ) {
		// Clear engine-owned log handles before closing all open slots so
		// Com_Printf during an in-process FS_Restart does not write to a
		// closed or recycled handle.
		Com_CloseLogfiles();
	}

	for(i = 1; i < FS_HandleTableSize(); i++) {
		if ( FS_HandleIsOpen( fsh[i] ) ) {
			if ( !keepModuleFiles ) FS_FCloseFile(i);
			else if ( fsh[i].zipFile ) Com_Error(ERR_FATAL, "FS_Shutdown: tried to keep module files when at least one module file is inside of a pak");
		}
	}

	// LOAD-08: Wait for any in-flight map preload job BEFORE acquiring locateLock.
	FS_PreloadClear();

	// Wait for any worker threads inside FS_FetchLocated and invalidate old
	// locations BEFORE freeing pack_t objects (FND-124).
	{
		std::unique_lock<std::shared_mutex> locateLock( fs_locateMutex );
		FS_LocateInvalidate();

		// free everything
		for ( p = fs_searchpaths ; p ; p = next ) {
			next = p->next;

			if ( p->pack ) {
				FS_FreePak( p->pack );
			}
			if ( p->dir ) {
				FS_FreeLooseIndex( p->dir );
				Z_Free( p->dir );
			}
			Z_Free( p );
		}

		// any FS_ calls will now be an error until reinitialized
		fs_searchpaths = nullptr;
	}
	FS_FetchThreadRelease();

	Cmd_RemoveCommand( "path" );
	Cmd_RemoveCommand( "dir" );
	Cmd_RemoveCommand( "fdir" );
	Cmd_RemoveCommand( "touchFile" );
	Cmd_RemoveCommand( "which" );
	Cmd_RemoveCommand( "fs_restart" );
}

/*
================
FS_Startup
================
*/
void FS_Startup( const char *gameId ) {
	const char *homePath;
	char dataRoot[MAX_OSPATH];
	char writeErr[512];

	Com_Printf( "----- FS_Startup -----\n" );

	fs_packFiles = 0;

	fs_debug = Cvar_Get( "fs_debug", "0", 0,
		"print every file the engine opens and where it found it" );
	fs_basepath = Cvar_Get ("fs_basepath", Sys_DefaultInstallPath(), CVAR_INIT|CVAR_PROTECTED );
	fs_datapath = Cvar_Get ("fs_datapath", "", CVAR_INIT|CVAR_PROTECTED,
		"override root of game data tree (-data / DF3_DATA / <basepath>/data)" );
	fs_basegame = Cvar_Get ("fs_basegame", "", CVAR_INIT,
		"an extra mod folder searched under the base path" );
	homePath = Sys_DefaultHomePath();
	if (!homePath || !homePath[0]) {
		homePath = fs_basepath->string;
	}
	fs_homepath = Cvar_Get ("fs_homepath", homePath, CVAR_INIT|CVAR_PROTECTED );
	fs_gamedirvar = Cvar_Get ("fs_game", "", CVAR_INIT,
		"which mod folder to load on top of the game data" );

	// LOAD-06. CVAR_INIT because it decides what happens at FS_AddGameDirectory
	// and a directory already walked cannot be un-walked from the console.
	fs_looseIndex = Cvar_Get( "fs_looseIndex", "1", CVAR_INIT,
		"index the files under each directory search path once, so a name that "
		"is not there costs a hash instead of a failing open" );
	fs_dirbeforepak = Cvar_Get("fs_dirbeforepak", "0", CVAR_INIT|CVAR_PROTECTED,
		"search loose files before archives, so a file on disk wins over the same name in a pk3" );
	fs_embeddedAssets = Cvar_Get("fs_embeddedAssets", "1", CVAR_INIT,
		"mount built-in embedded assets.zip at lowest search priority (loose assets/ overrides it)" );

	// FMT-10 (DF-Shared-Formats section 6): portable user root must be writable at startup.
	if ( fs_homepath->string[0] ) {
		FS_CreatePath( va( "%s%c", fs_homepath->string, PATH_SEP ) );
		if ( !DF3_CheckWritable( fs_homepath->string, writeErr, sizeof( writeErr ) ) ) {
			Com_Error( ERR_FATAL, "%s", writeErr );
		}
	}

	// Resolve <data> root: fs_datapath (-data) > DF3_DATA > <fs_basepath>/data.
	if ( !DF3_DataRootFor( fs_datapath->string, getenv( "DF3_DATA" ),
						   fs_basepath->string, dataRoot, sizeof( dataRoot ) ) ) {
		Com_Error( ERR_FATAL, "DF3: the path of the data directory does not fit" );
	}

	// Discover games under <data>/*/game.dfscript and log non-game subdirs once.
	{
		df3GameEntry_t discovered[DF3_GAMES_MAX];
		char skipped[1024];
		const int numDiscovered = DF3_DiscoverGames( dataRoot, discovered, DF3_GAMES_MAX,
													 skipped, sizeof( skipped ) );
		if ( skipped[0] ) {
			Com_Printf( "%s", skipped );
		}
		if ( numDiscovered > 0 ) {
			Com_Printf( "DF3: discovered %d game(s) under %s:", numDiscovered, dataRoot );
			for ( int i = 0; i < numDiscovered; ++i ) {
				Com_Printf( " %s", discovered[i].id );
			}
			Com_Printf( "\n" );
		}
	}

	// Add search path elements in reverse priority order (last added wins):
	//   0. Embedded platform assets (<embedded>:assets.zip, lowest priority, PKG-01)
	//   1. Platform assets (<fs_basepath>/assets, loose disk overrides embedded)
	//   2. Shared game data (<dataRoot>/shared)
	//   3. Selected game data (<dataRoot>/<id>)
	//   4. Portable player writes (<fs_homepath>/<id>)
	//   5. Optional mod layers (fs_basegame, fs_game)
	if ( fs_embeddedAssets && fs_embeddedAssets->integer && df3_embedded_assets_zip_size >= 22 ) {
		auto zp = std::make_unique<df3::ZipPack>();
		std::string err;
		if ( zp->OpenMemory( df3_embedded_assets_zip, df3_embedded_assets_zip_size, err ) ) {
			pack_t *embPak = FS_LoadZipPack( std::move( zp ), "<embedded>/assets.zip", "embedded_assets.zip" );
			if ( embPak ) {
				Q_strncpyz( embPak->pakPathname, "<embedded>", sizeof( embPak->pakPathname ) );
				Q_strncpyz( embPak->pakGamename, "assets", sizeof( embPak->pakGamename ) );
				fs_packFiles += embPak->numfiles;
				searchpath_t *embSearch = (searchpath_t *)Z_Malloc( sizeof( searchpath_t ), TAG_FILESYS, qtrue );
				embSearch->pack = embPak;
				embSearch->next = fs_searchpaths;
				fs_searchpaths = embSearch;
			}
		} else {
			Com_Printf( S_COLOR_YELLOW "WARNING: embedded assets.zip failed to mount: %s\n", err.c_str() );
		}
	}

	if ( fs_basepath->string[0] ) {
		FS_AddGameDirectory( fs_basepath->string, "assets" );
	}

#ifdef MACOS_X
	fs_apppath = Cvar_Get ("fs_apppath", Sys_DefaultAppPath(), CVAR_INIT|CVAR_PROTECTED );
	if ( fs_apppath->string[0] ) {
		FS_AddGameDirectory( fs_apppath->string, "assets" );
	}
#endif

	if ( dataRoot[0] ) {
		char sharedDir[MAX_OSPATH];
		char gameDataDir[MAX_OSPATH];
		Com_sprintf( sharedDir, sizeof( sharedDir ), "%s%cshared", dataRoot, PATH_SEP );
		if ( DF3_DirExists( sharedDir ) ) {
			FS_AddGameDirectory( dataRoot, "shared" );
		}
		if ( gameId && gameId[0] ) {
			// EF1 runs on EF2 rails: mount data/ef2 beneath data/ef1 so EF1 inherits
			// shared Starfleet/Borg/Klingon models, weapons, and AI without duplication.
			if ( !Q_stricmp( gameId, "ef1" ) ) {
				char ef2Dir[MAX_OSPATH];
				Com_sprintf( ef2Dir, sizeof( ef2Dir ), "%s%cef2", dataRoot, PATH_SEP );
				if ( DF3_DirExists( ef2Dir ) ) {
					FS_AddGameDirectory( dataRoot, "ef2" );
				}
			}
			Com_sprintf( gameDataDir, sizeof( gameDataDir ), "%s%c%s", dataRoot, PATH_SEP, gameId );
			if ( DF3_DirExists( gameDataDir ) ) {
				FS_AddGameDirectory( dataRoot, gameId );
			}
		}
	}

	// Player write root: <fs_homepath>/<id> (or com_homepath override).
	// When no game has been selected yet (picker mode, UI-20), skip mounting
	// a game write dir so nothing writes config/saves directly into user/.
	if ( fs_homepath->string[0] ) {
		const char *homeDir = ( com_homepath && com_homepath->string[0] )
			? com_homepath->string : Com_HomepathName();

		if ( homeDir && homeDir[0] ) {
			FS_AddGameDirectory( fs_homepath->string, homeDir );
		}
	}

	// Optional mod layers on top of the game.
	if ( fs_basegame->string[0] && Q_stricmp( fs_basegame->string, gameId ) ) {
		if ( fs_basepath->string[0] ) {
			FS_AddGameDirectory( fs_basepath->string, fs_basegame->string );
		}
		if ( fs_homepath->string[0] ) {
			FS_AddGameDirectory( fs_homepath->string, fs_basegame->string );
		}
	}

	if ( fs_gamedirvar->string[0] && Q_stricmp( fs_gamedirvar->string, gameId ) ) {
		if ( fs_basepath->string[0] ) {
			FS_AddGameDirectory( fs_basepath->string, fs_gamedirvar->string );
		}
		if ( fs_homepath->string[0] ) {
			FS_AddGameDirectory( fs_homepath->string, fs_gamedirvar->string );
		}
	}

	// A settings file written by a build that spelled it differently - CFG-01.
	// Done here rather than at either exec site: there are two of those and the
	// answer has to be the same for both, and this is the first moment the home
	// directory is known and readable.
	if ( Com_GameChosen() ) {
		FS_MigrateLegacyConfig();
	}

	// add our commands
	Cmd_AddCommand ("path", FS_Path_f);
	Cmd_AddCommand ("dir", FS_Dir_f );
	Cmd_AddCommand ("fdir", FS_NewDir_f );
	Cmd_AddCommand ("touchFile", FS_TouchFile_f );
	Cmd_AddCommand ("which", FS_Which_f );
	Cmd_AddCommand ("fs_restart", FS_Restart_f );

	// print the current search paths
	FS_Path_f();

	fs_gamedirvar->modified = qfalse; // We just loaded, it's not modified

	Com_Printf( "----------------------\n" );
	Com_Printf( "%d files in pk3 files\n", fs_packFiles );
}

/*
================
FS_InitFilesystem

Called only at inital startup, not when the filesystem
is resetting due to a game change
================
*/
void FS_InitFilesystem( void ) {
	// allow command line parms to override our defaults
	// we have to specially handle this, because normal command
	// line variable sets don't happen until after the filesystem
	// has already been initialized
	Com_StartupVariable( "fs_basepath" );
	Com_StartupVariable( "fs_datapath" );
	Com_StartupVariable( "fs_homepath" );
	Com_StartupVariable( "fs_game" );
	Com_StartupVariable( "fs_dirbeforepak" );
#ifdef MACOS_X
	Com_StartupVariable( "fs_apppath" );
#endif

	const char *gamedir = Cvar_VariableString("fs_game");
	if ( !FS_FilenameCompare( gamedir, Com_GameId() ) ) {
		Cvar_Set2( "fs_game", "", qtrue );
	}

	// try to start up normally
	FS_Startup( Com_GameId() );

	// Probe for the platform manifest under assets/.
	if ( FS_ReadFile( "manifest.def", nullptr ) <= 0 ) {
		Com_Error( ERR_FATAL,
				   "No game data found.\n\n"
				   "Looked for assets/manifest.def under:\n"
				   "  fs_basepath  %s\n"
				   "  fs_homepath  %s\n\n"
				   "That file ships with this engine, in assets/, beside "
				   "shaders.pak and fonts/. If you have it installed "
				   "elsewhere, start with\n  +set fs_basepath <path to the "
				   "folder containing assets/>",
				   fs_basepath->string, fs_homepath->string );
	}

	Q_strncpyz(lastValidBase, fs_basepath->string, sizeof(lastValidBase));
	Q_strncpyz(lastValidGame, fs_gamedirvar->string, sizeof(lastValidGame));
}

// FS_MigrateLegacyConfig
void FS_MigrateLegacyConfig( void )
{
	const char	*current = Com_ConfigName();
	const char	*legacy = Com_LegacyConfigName();

	if ( !Q_stricmp( current, legacy ) ) {
		return;		// nothing to migrate from
	}

	if ( FS_FileExists( current ) ) {
		return;		// there is already a settings file, and it wins
	}

	if ( !FS_FileExists( legacy ) ) {
		return;		// nothing to migrate
	}

	FS_Rename( legacy, current );

	Com_Printf( "settings: %s renamed to %s\n", legacy, current );
}

/*
================
FS_Restart
================
*/
void FS_Restart( qboolean inPlace ) {

	// free anything we currently have loaded
	FS_Shutdown( inPlace );

	// try to start up normally
	FS_Startup( Com_GameId() );

	// if we can't find our own data, assume that the paths are
	// busted and error out now, rather than getting an unreadable
	// graphics screen when the font fails to load.
	//
	// Same probe as FS_Startup's, and for the same reason - AST-27. This one
	// fires on a game folder change, so it is the one that catches a player
	// pointing fs_game at a directory that has nothing in it.
	if ( FS_ReadFile( "manifest.def", nullptr ) <= 0 ) {
		if (lastValidBase[0]) {
			Cvar_Set("fs_basepath", lastValidBase);
			Cvar_Set("fs_game", lastValidGame);
			lastValidBase[0] = '\0';
			lastValidGame[0] = '\0';
			FS_Restart();
			Com_Error( ERR_DROP, "Invalid game folder" );
			return;
		}
		Com_Error( ERR_FATAL, "No game data found: assets/manifest.def is missing" );
	}

	if ( Q_stricmp(fs_gamedirvar->string, lastValidGame) ) {
		// skip the jaconfig.cfg if "safe" is on the command line
		if ( !Com_SafeMode() ) {
			Cbuf_AddText ( va( "exec %s\n", DF3_CONFIG_NAME ) );
		}
	}

	Q_strncpyz(lastValidBase, fs_basepath->string, sizeof(lastValidBase));
	Q_strncpyz(lastValidGame, fs_gamedirvar->string, sizeof(lastValidGame));

}

/*
=================
FS_ConditionalRestart

Restart if necessary
=================
*/
qboolean FS_ConditionalRestart( void ) {
	if(fs_gamedirvar->modified) {
		FS_Restart();
		return qtrue;
	}
	return qfalse;
}

/*
========================================================================================

Handle based file calls for virtual machines

========================================================================================
*/

int		FS_FOpenFileByMode( const char *qpath, fileHandle_t *f, fsMode_t mode ) {
	int		r;
	qboolean	sync;

	sync = qfalse;

	switch( mode ) {
	case FS_READ:
		r = FS_FOpenFileRead( qpath, f, qtrue );
		break;
	case FS_WRITE:
		*f = FS_FOpenFileWrite( qpath );
		r = 0;
		if (*f == 0) {
			r = -1;
		}
		break;
	case FS_APPEND_SYNC:
		sync = qtrue;
		[[fallthrough]];
	case FS_APPEND:
		*f = FS_FOpenFileAppend( qpath );
		r = 0;
		if (*f == 0) {
			r = -1;
		}
		break;
	default:
		Com_Error( ERR_FATAL, "FSH_FOpenFile: bad mode" );
		return -1;
	}

	if (!f) {
		return r;
	}

	if ( *f ) {
		fsh[*f].fileSize = r;
	}
	fsh[*f].handleSync = sync;

	return r;
}

int		FS_FTell( fileHandle_t f ) {
	int pos;
	if (fsh[f].zipFile == qtrue) {
		if ( fsh[f].zipCursor ) {
			pos = (int)fsh[f].zipCursor->pos;
		} else {
			pos = unztell(fsh[f].handleFiles.file.z);
		}
	} else {
		pos = ftell(fsh[f].handleFiles.file.o);
	}
	return pos;
}

void	FS_Flush( fileHandle_t f ) {
	fflush(fsh[f].handleFiles.file.o);
}

void FS_FilenameCompletion( const char *dir, const char *ext, qboolean stripExt, callbackFunc_t callback, qboolean allowNonPureFilesOnDisk ) {
	int nfiles;
	char **filenames, filename[MAX_STRING_CHARS];

	filenames = FS_ListFilteredFiles( dir, ext, nullptr, &nfiles );

	FS_SortFileList( filenames, nfiles );

	// pass all the files to callback (FindMatches)
	for ( int i=0; i<nfiles; i++ ) {
		FS_ConvertPath( filenames[i] );
		Q_strncpyz( filename, filenames[i], MAX_STRING_CHARS );

		if ( stripExt )
			COM_StripExtension( filename, filename, sizeof( filename ) );

		callback( filename );
	}
	FS_FreeFileList( filenames );
}

const char *FS_GetCurrentGameDir(bool emptybase)
{
	if(fs_gamedirvar->string[0])
		return fs_gamedirvar->string;

	return emptybase ? "" : Com_GameId();
}

qboolean FS_WriteToTemporaryFile( const void *data, size_t dataLength, char **tempFilePath )
{
	// SP doesn't need to do this.
	return qfalse;
}
