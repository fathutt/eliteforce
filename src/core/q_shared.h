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

#ifndef __Q_SHARED_H
#define __Q_SHARED_H

// q_shared.h -- included first by ALL program modules.
// A user mod should never modify this file

#include "core/q_math.h"
#include "core/q_color.h"
#include "core/q_string.h"
// The numbers that differ between Jedi Outcast and Jedi Academy, in one table.
#include "core/game_limits.h"
#include <cstdint>

// TIME-01 / ENG-13: internal engine & game clocks use signed int64_t microseconds.
constexpr int64_t DF3_USEC_PER_MSEC = 1000LL;
constexpr int64_t DF3_USEC_PER_SEC  = 1000000LL;

inline constexpr int64_t DF3_MsToUs( int64_t ms ) { return ms * DF3_USEC_PER_MSEC; }
inline constexpr int64_t DF3_MsFToUs( double ms ) { return static_cast<int64_t>( ms * 1000.0 ); }
inline constexpr int64_t DF3_SecToUs( double sec ) { return static_cast<int64_t>( sec * 1000000.0 ); }
inline constexpr int DF3_UsToMs( int64_t us ) { return static_cast<int>( us / DF3_USEC_PER_MSEC ); }
inline constexpr double DF3_UsToSec( int64_t us ) { return static_cast<double>( us ) * 1e-6; }
inline constexpr float DF3_UsToSecF( int64_t us ) { return static_cast<float>( static_cast<double>( us ) * 1e-6 ); }
inline constexpr double DF3_UsToMsD( int64_t us ) { return static_cast<double>( us ) * 0.001; }
inline constexpr float DF3_UsToMsF( int64_t us ) { return static_cast<float>( static_cast<double>( us ) * 0.001 ); }
inline constexpr float DF3_UsRatio( int64_t num, int64_t den ) { return static_cast<float>( static_cast<double>( num ) / static_cast<double>( den ) ); }

#ifdef _MSC_VER

#pragma warning(disable : 4018)     // signed/unsigned mismatch
//#pragma warning(disable : 4032)		//formal parameter 'number' has different type when promoted
//#pragma warning(disable : 4051)		//type conversion; possible loss of data
//#pragma warning(disable : 4057)		// slightly different base types
#pragma warning(disable : 4100)		// unreferenced formal parameter
//#pragma warning(disable : 4115)		//'type' : named type definition in parentheses
#pragma warning(disable : 4125)		// decimal digit terminates octal escape sequence
#pragma warning(disable : 4127)		// conditional expression is constant
//#pragma warning(disable : 4136)		//conversion between different floating-point types
//#pragma warning(disable : 4201)		//nonstandard extension used : nameless struct/union
//#pragma warning(disable : 4214)		//nonstandard extension used : bit field types other than int
//#pragma warning(disable : 4220)		// varargs matches remaining parameters
#pragma warning(disable : 4244)		//'conversion' conversion from 'type1' to 'type2', possible loss of data
#pragma warning(disable : 4284)		// return type not UDT
//#pragma warning(disable : 4305)		// truncation from const double to float
#pragma warning(disable : 4310)		// cast truncates constant value
#pragma warning(disable : 4514)		//unreferenced inline/local function has been removed
#pragma warning(disable : 4710)		// not inlined
#pragma warning(disable : 4711)		// selected for automatic inline expansion
#pragma warning(disable : 4786)		// identifier was truncated
#pragma warning(disable : 5208)		// unnamed class used in typedef name cannot declare members other than non-static data members, member enumerations, or member classes

#pragma warning(disable : 4996)		// This function or variable may be unsafe.

#endif

// Gore: model decals, the marks a blaster leaves. Unconditional now.
#define _G2_GORE

// The engine's own name, and where it keeps the player's things.
const char *Com_ProductName( void );	// "df3_jo" / "df3_ja"
const char *Com_WindowTitle( void );
void		Com_SetWindowTitle( const char *title );
const char *Com_GameId( void );			// directory id under data/ and user/ ("ja", "jo", ...)
void		Com_SetGameId( const char *id );
void		Com_ClearGameId( void );
qboolean	Com_GameChosen( void );		// qtrue once com_game has been selected
const char *Com_HomepathName( void );	// directory name under user/ (same as Com_GameId)
const char *Com_ConfigName( void );		// "config.cfg" - see CFG-01
const char *Com_LegacyConfigName( void );	// PRODUCT_NAME ".cfg", migrated from once

#define DF3_CONFIG_NAME Com_ConfigName()

// Further than anything in a map, used as the starting value of a
// shortest-distance search. It lived in the gamecode's own g_local.h, and the
// engine used it anyway - tri_coll_test.cpp, which is engine code compiled into
// the game library, reached for it through an include of g_local.h that it
// otherwise needed nothing from. A number with no game logic in it belongs
// where both sides can see it.
#define DF3_INFINITE			16777216

#define VALIDSTRING( a )	( ( a != NULL ) && ( a[0] != '\0' ) )

//JAC: Added
#define ARRAY_LEN( x ) ( sizeof( x ) / sizeof( *(x) ) )
#define STRING( a ) #a
#define XSTRING( a ) STRING( a )

#ifndef FINAL_BUILD
#ifdef _WIN32
#define G2_PERFORMANCE_ANALYSIS
#endif
#endif

#include <assert.h>
#include <math.h>
#include <float.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <ctype.h>
#include <limits.h>
#include <errno.h>
#include <stddef.h>

#ifdef __cplusplus
#include <cmath>
#endif


//Ignore __attribute__ on non-gcc platforms
#if !defined(__GNUC__) && !defined(__attribute__)
	#define __attribute__(x)
#endif

#if defined(__GNUC__)
	#define UNUSED_VAR __attribute__((unused))
#else
	#define UNUSED_VAR
#endif

#if (defined _MSC_VER)
	#define Q_EXPORT __declspec(dllexport)
#elif (defined __SUNPRO_C)
	#define Q_EXPORT __global
#elif ((__GNUC__ >= 3) && (!__EMX__) && (!sun))
	#define Q_EXPORT __attribute__((visibility("default")))
#else
	#define Q_EXPORT
#endif

// this is the define for determining if we have an asm version of a C function
#if (defined(_M_IX86) || defined(__i386__)) && !defined(__sun__)
	#define id386	1
#else
	#define id386	0
#endif

#if (defined(powerc) || defined(powerpc) || defined(ppc) || defined(__ppc) || defined(__ppc__)) && !defined(C_ONLY)
	#define idppc	1
#else
	#define idppc	0
#endif

#include "core/q_platform.h"


// ================================================================
// TYPE DEFINITIONS
// ================================================================

using qhandle_t = int32_t;
using thandle_t = int32_t;
using fxHandle_t = int32_t;
using sfxHandle_t = int32_t;
using fileHandle_t = int32_t;
using clipHandle_t = int32_t;

#define NULL_HANDLE ((qhandle_t)0)
#define NULL_SOUND ((sfxHandle_t)0)
#define NULL_FX ((fxHandle_t)0)
#define NULL_SFX ((sfxHandle_t)0)
#define NULL_FILE ((fileHandle_t)0)
#define NULL_CLIP ((clipHandle_t)0)

#define PAD(base, alignment)	(((base)+(alignment)-1) & ~((alignment)-1))
#define PADLEN(base, alignment)	(PAD((base), (alignment)) - (base))

#define PADP(base, alignment)	((void *) PAD((intptr_t) (base), (alignment)))

#ifdef __GNUC__
#define QALIGN(x) __attribute__((aligned(x)))
#else
#define QALIGN(x)
#endif

#ifndef NULL
// NOTE: This is all c++ so casting to void * is wrong
#define NULL ((void *)0)
#endif

#define INT_ID( a, b, c, d ) (uint32_t)((((a) & 0xff) << 24) | (((b) & 0xff) << 16) | (((c) & 0xff) << 8) | ((d) & 0xff))

// the game guarantees that no string from the network will ever
// exceed MAX_STRING_CHARS
#define	MAX_STRING_CHARS	1024	// max length of a string passed to Cmd_TokenizeString
#define	MAX_STRING_TOKENS	1024	// max tokens resulting from Cmd_TokenizeString
#define	MAX_TOKEN_CHARS		1024	// max length of an individual token

#define	MAX_INFO_STRING		1024
#define	MAX_INFO_KEY		1024
#define	MAX_INFO_VALUE		1024

#define	BIG_INFO_STRING		8192  // used for system info key only
#define	BIG_INFO_KEY		  8192
#define	BIG_INFO_VALUE		8192

#define	MAX_QPATH			256		// max length of a game pathname (FMT-20: raised from 64)
#ifdef PATH_MAX
#define MAX_OSPATH			PATH_MAX
#else
#define	MAX_OSPATH			256		// max length of a filesystem pathname
#endif

#define	MAX_NAME_LENGTH		32		// max length of a client name

// paramters for command buffer stuffing
typedef enum {
	EXEC_NOW,			// don't return until completed, a VM should NEVER use this,
						// because some commands might cause the VM to be unloaded...
	EXEC_INSERT,		// insert at current position, but don't run yet
	EXEC_APPEND			// add to end of the command buffer (normal case)
} cbufExec_t;


//
// these aren't needed by any of the VMs.  put in another header?
//
#define	MAX_MAP_AREA_BYTES		32		// bit vector of area visibility

// Light Style Constants

#define LS_STYLES_START			0
#define LS_NUM_STYLES			32
#define	LS_SWITCH_START			(LS_STYLES_START+LS_NUM_STYLES)
#define LS_NUM_SWITCH			32
#define MAX_LIGHT_STYLES		64

// print levels from renderer (FIXME: set up for game / cgame?)
typedef enum {
	PRINT_ALL,
	PRINT_DEVELOPER,		// only print when "developer 1"
	PRINT_WARNING,
	PRINT_ERROR
} printParm_t;

// parameters to the main Error routine
typedef enum {
	ERR_FATAL,					// exit the entire game with a popup window
	ERR_DROP,					// print to console and disconnect from game
	ERR_DISCONNECT,				// don't kill server
} errorParm_t;

// font rendering values used by ui and cgame
#define PROP_GAP_WIDTH			2 // 3
#define PROP_SPACE_WIDTH		4
#define PROP_HEIGHT				16

#define PROP_TINY_SIZE_SCALE	1
#define PROP_SMALL_SIZE_SCALE	1
#define PROP_BIG_SIZE_SCALE		1
#define PROP_GIANT_SIZE_SCALE	2

#define PROP_TINY_HEIGHT		10
#define PROP_GAP_TINY_WIDTH		1
#define PROP_SPACE_TINY_WIDTH	3

#define PROP_BIG_HEIGHT			24
#define PROP_GAP_BIG_WIDTH		3
#define PROP_SPACE_BIG_WIDTH	6


#define BLINK_DIVISOR			600
#define PULSE_DIVISOR			75

#define UI_LEFT			0x00000000	// default
#define UI_CENTER		0x00000001
#define UI_RIGHT		0x00000002
#define UI_FORMATMASK	0x00000007
#define UI_SMALLFONT	0x00000010
#define UI_BIGFONT		0x00000020	// default

#define UI_DROPSHADOW	0x00000800
#define UI_BLINK		0x00001000
#define UI_INVERSE		0x00002000
#define UI_PULSE		0x00004000


#define Com_Memset memset
#define Com_Memcpy memcpy

// stuff for TA's ROQ cinematic code...
//
#define CIN_system	1
#define CIN_loop	2
#define	CIN_hold	4
#define CIN_silent	8
#define CIN_shader	16
#define CIN_holdFirst	32


// all drawing is done to a 640*480 virtual screen size
// and will be automatically scaled to the real resolution
#define	SCREEN_WIDTH		640
#define	SCREEN_HEIGHT		480

#define TINYCHAR_WIDTH		(SMALLCHAR_WIDTH)
#define TINYCHAR_HEIGHT		(SMALLCHAR_HEIGHT/2)

#define SMALLCHAR_WIDTH		8
#define SMALLCHAR_HEIGHT	16

#define BIGCHAR_WIDTH		16
#define BIGCHAR_HEIGHT		16

#define	GIANTCHAR_WIDTH		32
#define	GIANTCHAR_HEIGHT	48


#define MAX_BATTERIES	2500

#define ENUM2STRING(arg)   { #arg,arg }

//=============================================

char	*COM_SkipPath( char *pathname );
const char	*COM_GetExtension( const char *name );
void	COM_StripExtension( const char *in, char *out, int destsize );
qboolean COM_CompareExtension(const char *in, const char *ext);
void	COM_DefaultExtension( char *path, int maxSize, const char *extension );

//JLFCALLOUT include MPNOTUSED
void	 COM_ParseInit( void );
void	 COM_BeginParseSession( void );
void	 COM_EndParseSession( void );

// For compatibility with shared code
QINLINE void COM_BeginParseSession( const char * /*sessionName*/ )
{
	COM_BeginParseSession();
}

class COM_ParseSession {
public:
	COM_ParseSession() { COM_BeginParseSession(); };
	~COM_ParseSession() { COM_EndParseSession(); };
};

int		 COM_GetCurrentParseLine( void );
char	*COM_Parse( const char **data_p );
char	*COM_ParseExt( const char **data_p, qboolean allowLineBreak );
int		 COM_Compress( char *data_p );
qboolean COM_ParseString( const char **data, const char **s );
qboolean COM_ParseInt( const char **data, int *i );
qboolean COM_ParseFloat( const char **data, float *f );
qboolean COM_ParseVec4( const char **buffer, vec4_t *c);

// data is an in/out parm, returns a parsed out token

void	COM_MatchToken( char**buf_p, char *match );

qboolean SkipBracedSection (const char **program);
void SkipRestOfLine ( const char **data );

void Parse1DMatrix (const char **buf_p, int x, float *m);
void Parse2DMatrix (const char **buf_p, int y, int x, float *m);
void Parse3DMatrix (const char **buf_p, int z, int y, int x, float *m);
int Com_HexStrToInt( const char *str );

// RATL-08, first function after va(). The numbering differs between the two
// overloads and that is the whole trap: here the format is the THIRD parameter
// and the variables start at the fourth, while in the array-bound overload
// below there is no size argument, so the format is second and the variables
// start at the third. Giving both the same numbers is how an attribute becomes
// noise instead of a check.
int	QDECL Com_sprintf (char *dest, int size, const char *fmt, ...) Q_PRINTF_FORMAT( 3, 4 );

#if defined(__cplusplus)
// The same, with the size taken from the type instead of from the caller - the
// third of the family described in src/core/q_string.h, and here rather
// than there because Com_sprintf is declared here.
template<size_t N>
inline int Com_sprintf( char (&dest)[N], const char *fmt, ... ) {
	va_list argptr;
	va_start( argptr, fmt );
	const int ret = Q_vsnprintf( dest, N, fmt, argptr );
	va_end( argptr );
	dest[N - 1] = '\0';
	return ret;
}
#endif

char *Com_SkipTokens( char *s, int numTokens, const char *sep );
char *Com_SkipCharset( char *s, const char *sep );


// mode parm for FS_FOpenFile
typedef enum {
	FS_READ,
	FS_WRITE,
	FS_APPEND,
	FS_APPEND_SYNC
} fsMode_t;

typedef enum {
	FS_SEEK_CUR,
	FS_SEEK_END,
	FS_SEEK_SET
} fsOrigin_t;

//=============================================
char	* QDECL va(const char *format, ...) Q_PRINTF_FORMAT( 1, 2 );

#define TRUNCATE_LENGTH	64
void Com_TruncateLongString( char *buffer, const char *s );

//=============================================

//
// key / value info strings
//
const char *Info_ValueForKey( const char *s, const char *key );
void Info_RemoveKey( char *s, const char *key );
void Info_SetValueForKey( char *s, const char *key, const char *value );
qboolean Info_Validate( const char *s );
void Info_NextPair( const char **s, char key[MAX_INFO_KEY], char value[MAX_INFO_VALUE] );

// this is only here so the functions in q_shared.c and bg_*.c can link
void	NORETURN QDECL Com_Error( int level, const char *error, ... ) Q_PRINTF_FORMAT( 2, 3 );
void	QDECL Com_Printf( const char *msg, ... ) Q_PRINTF_FORMAT( 1, 2 );


/*
==========================================================

CVARS (console variables)

Many variables can be used for cheating purposes, so when
cheats is zero, force all unspecified variables to their
default values.
==========================================================
*/

#define	CVAR_NONE			0	// no flags, spelled rather than written as a bare zero
#define	CVAR_TEMP			0	// can be set even when cheats are disabled, but is not archived
#define	CVAR_ARCHIVE		1	// set to cause it to be saved to vars.rc
								// used for system variables, not for player
								// specific configurations
// Bits 2, 4, 8 (legacy MP CVAR_USERINFO/SERVERINFO/SYSTEMINFO) removed in ENG-16.
#define	CVAR_INIT			16	// don't allow change from console at all,
								// but can be set from the command line
#define	CVAR_LATCH			32	// will only change when C code next does
								// a Cvar_Get(), so it can't be changed
								// without proper initialization.  modified
								// will be set, even though the value hasn't
								// changed yet
#define	CVAR_ROM			64	// display only, cannot be set by user at all
#define	CVAR_USER_CREATED	128	// created by a set command
#define	CVAR_SAVEGAME		256	// store this in the savegame
#define CVAR_CHEAT			512	// can not be changed if cheats are disabled
#define CVAR_NORESTART		1024	// do not clear when a cvar_restart is issued

#define CVAR_SERVER_CREATED	2048	// cvar was created by a server the client connected to.
#define CVAR_VM_CREATED		4096	// cvar was created exclusively in one of the VMs.
#define CVAR_PROTECTED		8192	// prevent modifying this var from VMs or the server
#define CVAR_NODEFAULT		16384	// do not write to config if matching with default value

#define CVAR_ARCHIVE_ND		(CVAR_ARCHIVE | CVAR_NODEFAULT)
// These flags are only returned by the Cvar_Flags() function
#define CVAR_MODIFIED		0x40000000		// Cvar was modified
#define CVAR_NONEXISTENT	0x80000000		// Cvar doesn't exist.

// nothing outside the Cvar_*() functions should modify these fields!
typedef struct cvar_s {
	char		*name;
	char		*string;
	// What this cvar is for, in one line. Optional and NULL for most of the
	// engine's own cvars; the Vulkan renderer documents all 178 of its own this
	// way, and a settings screen generated from cvars needs somewhere to read
	// that from. See the project backlog.
	char		*description;
	char		*resetString;		// cvar_restart will reset to this value
	char		*latchedString;		// for CVAR_LATCH vars
	int			flags;
	qboolean	modified;			// set each time the cvar is changed
	int			modificationCount;	// incremented each time the cvar is changed
	float		value;				// atof( string )
	int			integer;			// atoi( string )
	qboolean	validate;
	qboolean	integral;
	float		min;
	float		max;
	struct cvar_s *next;
	struct cvar_s *prev;
	struct cvar_s *hashNext;
	struct cvar_s *hashPrev;
	int			hashIndex;
} cvar_t;

#define	MAX_CVAR_VALUE_STRING	256

using cvarHandle_t = int;

// the modules that run in the virtual machine can't access the cvar_t directly,
// so they must ask for structured updates
typedef struct {
	cvarHandle_t	handle;
	int			modificationCount;
	float		value;
	int			integer;
	char		string[MAX_CVAR_VALUE_STRING];
} vmCvar_t;

/*
==============================================================

COLLISION DETECTION

==============================================================
*/

#include "core/surfaceflags.h"			// shared with the q3map utility

// a trace is returned when a box is swept through the world
typedef struct trace_s {
	qboolean	allsolid;	// if true, plane is not valid
	qboolean	startsolid;	// if true, the initial point was in a solid area
	float		fraction;	// time completed, 1.0 = didn't hit anything
	vec3_t		endpos;		// final position
	cplane_t	plane;		// surface normal at impact, transformed to world space
	int			surfaceFlags;	// surface hit
	int			contents;	// contents on other side of surface hit
	int			entityNum;	// entity the contacted sirface is a part of
} trace_t;

// trace->entityNum can also be 0 to (MAX_GENTITIES-1)
// or ENTITYNUM_NONE, ENTITYNUM_WORLD


// markfragments are returned by CM_MarkFragments()
typedef struct {
	int		firstPoint;
	int		numPoints;
} markFragment_t;



typedef struct {
	vec3_t		origin;
	vec3_t		axis[3];
} orientation_t;

//=====================================================================


// in order from highest priority to lowest
// if none of the catchers are active, bound key strings will be executed
// Input focus is owned by Con_IsOpen() and RmlUi (UI-100 removed KEYCATCH_CONSOLE).


// sound channels
// channel 0 never willingly overrides
// other channels will allways override a playing sound on that channel
#include "core/channels.h"

/*
========================================================================

  ELEMENTS COMMUNICATED ACROSS THE NET

========================================================================
*/

#define	ANGLE2SHORT(x)	((int)((x)*65536/360) & 65535)
#define	SHORT2ANGLE(x)	((x)*(360.0/65536))

#define	SNAPFLAG_RATE_DELAYED	1
#define	SNAPFLAG_NOT_ACTIVE		2	// snapshot used during connection and for zombies
#define SNAPFLAG_SERVERCOUNT	4	// toggled every map_restart so transitions can be detected

//
// per-level limits
//
#define	MAX_CLIENTS			1 // 128		// absolute limit

#define	GENTITYNUM_BITS		12		// 4096 entities for 3-4 map stitched planets
#define	MAX_GENTITIES		(1<<GENTITYNUM_BITS)
#define	MAX_SNAPSHOT_ENTITIES	MAX_GENTITIES

// entitynums are communicated with GENTITY_BITS, so any reserved
// values thatare going to be communcated over the net need to
// also be in this range
#define	ENTITYNUM_NONE		(MAX_GENTITIES-1)
#define	ENTITYNUM_WORLD		(MAX_GENTITIES-2)
#define	ENTITYNUM_MAX_NORMAL	(MAX_GENTITIES-2)


#define	MAX_MODELS			DF3_MAX_MODELS

#define	MAX_SOUNDS			DF3_MAX_SOUNDS

#define MAX_SUB_BSP			32

#define	MAX_SUBMODELS		2048	// raised from 512 for stitched multi-part levels

#define MAX_FX				DF3_MAX_FX

#define MAX_WORLD_FX		DF3_MAX_WORLD_FX

/*
Ghoul2 Insert Start
*/
#define	MAX_CHARSKINS		64		// character skins

// Typed server->client level state slots (ARC-93).
enum class df3StateSlot : int {
	ServerInfo = 0,
	SystemInfo,
	Music,
	Message,
	Items,
	AmbientSet,
	SkyboxOrg,
	DynamicMusicState,
	Models,
	Sounds,
	Players,
	LightStyles,
	BspModels,
	Effects,
	CharSkins,
	WorldFx,
	Count
};

constexpr int DF3_LevelStateCapacity( df3StateSlot slot ) {
	switch ( slot ) {
	case df3StateSlot::ServerInfo:        return 1;
	case df3StateSlot::SystemInfo:        return 1;
	case df3StateSlot::Music:             return 1;
	case df3StateSlot::Message:           return 1;
	case df3StateSlot::Items:             return 1;
	case df3StateSlot::AmbientSet:        return 1;
	case df3StateSlot::SkyboxOrg:         return 1;
	case df3StateSlot::DynamicMusicState: return 1;
	case df3StateSlot::Models:            return MAX_MODELS;
	case df3StateSlot::Sounds:            return MAX_SOUNDS;
	case df3StateSlot::Players:           return MAX_CLIENTS;
	case df3StateSlot::LightStyles:       return MAX_LIGHT_STYLES * 3;
	case df3StateSlot::BspModels:         return MAX_SUB_BSP;
	case df3StateSlot::Effects:           return MAX_FX;
	case df3StateSlot::CharSkins:         return MAX_CHARSKINS;
	case df3StateSlot::WorldFx:           return MAX_WORLD_FX;
	default:                              return 0;
	}
}

constexpr bool DF3_IsValidStateSlot( int rawSlot ) {
	return rawSlot >= 0 && rawSlot < static_cast<int>( df3StateSlot::Count );
}

//=========================================================

// bit field limits
#define	MAX_STATS				16

#include "core/persindex.h"
#define	MAX_PERSISTANT			16
static_assert(PERS_SPAWN_COUNT < MAX_PERSISTANT,
	"persEnum_t has outgrown playerState_t::persistant - raise MAX_PERSISTANT");

#define	MAX_POWERUPS			16
#define	MAX_WEAPONS				32
#define MAX_AMMO				10
#include "core/invindex.h"
#define MAX_INVENTORY			15
static_assert(INV_MAX <= MAX_INVENTORY,
	"the inventory enumeration has outgrown playerState_t::inventory - raise MAX_INVENTORY");
#define MAX_SECURITY_KEYS		5
#define MAX_SECURITY_KEY_MESSSAGE		24

#define	MAX_PS_EVENTS			2		// this must be a power of 2 unless you change some &'s to %'s -ste


#define MAX_WORLD_COORD		( 64*1024 )
#define MIN_WORLD_COORD		( -64*1024 )
#define WORLD_SIZE			( MAX_WORLD_COORD - MIN_WORLD_COORD )

typedef enum
{
	WHL_NONE,
	WHL_ANKLES,
	WHL_KNEES,
	WHL_WAIST,
	WHL_TORSO,
	WHL_SHOULDERS,
	WHL_HEAD,
	WHL_UNDER
} waterHeightLevel_t;

// WHICH OF THE FIVE THE HEAD-UP DISPLAY IS IN.
// ZERO IS "NOTHING TO SHOW", AND IT WAS THE OTHER WAY ROUND UNTIL A MUTATION
// PROVED IT COULD NOT BE.
typedef enum
{
	HUDMODE_NONE = 0,		// nothing to show: dead, a misc_camera, or a
							// player state nobody has answered for yet
	HUDMODE_FOOT,
	HUDMODE_EMPLACED,
	HUDMODE_ATST,
	HUDMODE_TURRET,
	HUDMODE_VEHICLE,
	HUDMODE_NUM_MODES
} hudMode_t;

// Clean single-player player state structure shared by engine client/server snapshots.
typedef struct playerState_s
{
	int64_t	commandTime;		// cmd->serverTime of last executed command (usec)
	int			pm_type;
	int			bobCycle;			// for view bobbing and footstep generation
	int			pm_flags;			// ducked, jump_held, etc
	int64_t	pm_time;

	vec3_t		origin;
	vec3_t		velocity;
	int64_t	weaponTime;
	int64_t	weaponChargeTime;
	int64_t	rechargeTime;		// for the phaser
	int			gravity;
	int			leanofs;
	int			friction;
	int			speed;
	int			delta_angles[3];

	int			groundEntityNum;// ENTITYNUM_NONE = in air
	int			legsAnim;
	int64_t	legsAnimTimer;
	int			torsoAnim;
	int64_t	torsoAnimTimer;
	int			movementDir;

	int			eFlags;

	int			eventSequence;
	int			events[MAX_PS_EVENTS];
	int			eventParms[MAX_PS_EVENTS];

	int			externalEvent;
	int			externalEventParm;
	int64_t	externalEventTime;

	int			clientNum;
	int			weapon;
	int			weaponstate;

	int			batteryCharge;
	int			batteryChargeSub;
	int64_t		batteryRechargeTime;

	vec3_t		viewangles;
	float		legsYaw;
	int			viewheight;

	// damage feedback
	int			damageEvent;
	int			damageYaw;
	int			damagePitch;
	int			damageCount;

	int			stats[MAX_STATS];
	int			persistant[MAX_PERSISTANT];
	int64_t	powerups[MAX_POWERUPS];
	int			ammo[MAX_AMMO];
	int			inventory[MAX_INVENTORY];
	char  		security_key_message[MAX_SECURITY_KEYS][MAX_SECURITY_KEY_MESSSAGE];

	vec3_t		serverViewOrg;
	int			viewEntity;

	int64_t	useTime;
	int64_t	lastShotTime;
	int64_t	lastOnGround;
	int64_t	lastStationary;
	int			weaponShotCount;

	int			taunting;
	float		jumpZStart;
	vec3_t		moveDir;

	float		waterheight;
	waterHeightLevel_t	waterHeightLevel;

	qboolean	ikStatus;
	int			heldClient;
	int			heldByClient;
	int			heldByBolt;
	int			heldByBone;

	int			vehTurnaroundIndex;
	int64_t	vehTurnaroundTime;

	int			brokenLimbs;
	int64_t	electrifyTime;
} playerState_t;
//====================================================================


//
// usercmd_t->button bits, many of which are generated by the client system,
// so they aren't game/cgame only definitions
//
#define	BUTTON_ATTACK		1
#define	BUTTON_FORCE_LIGHTNING	2			// displays talk balloon and disables actions
#define	BUTTON_USE_FORCE	4
#define	BUTTON_FORCE_DRAIN	8			// draining
#define	BUTTON_BLOCKING		8
#define	BUTTON_VEH_SPEED	8			// used for some horrible vehicle hack... :)
#define	BUTTON_WALKING		16			// walking can't just be infered from MOVE_RUN because a key pressed late in the frame will
										// only generate a small move value for that frame walking will use different animations and
										// won't generate footsteps
#define	BUTTON_USE			32			// the ol' use key returns!
#define BUTTON_FORCEGRIP	64			//
#define BUTTON_ALT_ATTACK	128

#define	BUTTON_FORCE_FOCUS	256			// any key whatsoever
#define	BUTTON_SPRINT		512			// player sprint (+speed / Shift)

#define	MOVE_RUN			120			// if forwardmove or rightmove are >= MOVE_RUN,
										// then BUTTON_WALKING should be set


typedef enum
{
	GENCMD_FORCE_HEAL = 1,
	GENCMD_FORCE_SPEED,
	GENCMD_FORCE_THROW,
	GENCMD_FORCE_PULL,
	GENCMD_FORCE_DISTRACT,
	GENCMD_FORCE_GRIP,
	GENCMD_FORCE_LIGHTNING,
	GENCMD_FORCE_RAGE,
	GENCMD_FORCE_PROTECT,
	GENCMD_FORCE_ABSORB,
	GENCMD_FORCE_DRAIN,
	GENCMD_FORCE_SEEING,
} genCmds_t;


// usercmd_t is sent to the server each client frame
// !!!!!!!!!! LOADSAVE-affecting structure !!!!!!!!!!
typedef struct usercmd_s {
	int64_t	serverTime;
	int		buttons;
	byte	weapon;
	int		angles[3];
	byte	generic_cmd;
	signed char	forwardmove, rightmove, upmove;
} usercmd_t;

//===================================================================

// if entityState->solid == SOLID_BMODEL, modelindex is an inline model number
#define	SOLID_BMODEL	0xffffff

typedef enum {// !!!!!!!!!!! LOADSAVE-affecting struct !!!!!!!!!!
	TR_STATIONARY,
	TR_INTERPOLATE,				// non-parametric, but interpolate between snapshots
	TR_LINEAR,
	TR_LINEAR_STOP,
	TR_NONLINEAR_STOP,
	TR_SINE,					// value = base + sin( time / duration ) * delta
	TR_GRAVITY
} trType_t;

typedef struct trajectory_s {
	trType_t	trType;
	int64_t	trTime;
	int64_t	trDuration;			// if non 0, trTime + trDuration = stop time (usec)
	vec3_t	trBase;
	vec3_t	trDelta;			// velocity, etc
} trajectory_t;


// entityState_t is the information conveyed from the server
// in an update message about entities that the client will
// need to render in some way
// Different eTypes may use the information in different ways
// The messages are delta compressed, so it doesn't really matter if
// the structure size is fairly large

typedef struct entityState_s {// !!!!!!!!!!! LOADSAVE-affecting struct !!!!!!!!!!!!!
	int		number;			// entity index
	int		eType;			// entityType_t
	int		eFlags;

	trajectory_t	pos;	// for calculating position
	trajectory_t	apos;	// for calculating angles

	int64_t	time;
	int64_t	time2;

	vec3_t	origin;
	vec3_t	origin2;

	vec3_t	angles;
	vec3_t	angles2;

	int		otherEntityNum;	// shotgun sources, etc
	int		otherEntityNum2;

	int		groundEntityNum;	// -1 = in air

	int		constantLight;	// r + (g<<8) + (b<<16) + (intensity<<24)
	int		loopSound;		// constantly loop this sound

	int		modelindex;
	int		modelindex2;
	int		modelindex3;
	int		clientNum;		// 0 to (MAX_CLIENTS - 1), for players and corpses
	int		frame;

	int		solid;			// for client side prediction, gi.linkentity sets this properly

	int		event;			// impulse events -- muzzle flashes, footsteps, etc
	int		eventParm;

	// for players
	int		powerups;		// bit flags
	int		weapon;			// determines weapon and flash model, etc
	int		legsAnim;		//
	int64_t	legsAnimTimer;	// don't change low priority animations on legs until this runs out
	int		torsoAnim;		//
	int64_t	torsoAnimTimer;	// don't change low priority animations on torso until this runs out

	int		scale;			//Scale players

	vec3_t	vehicleAngles;
	int		vehicleArmor;
	int		m_iVehicleNum;

	vec3_t	modelScale;
	int		radius;
	int		boltInfo;

	qboolean	isPortalEnt;
} entityState_t;


typedef enum {
	CA_UNINITIALIZED,
	CA_DISCONNECTED, 	// not talking to a server
	CA_CHALLENGING,		// sending connect packet to the local server
	CA_CONNECTED,		// netchan_t established, getting gamestate
	CA_LOADING,			// only during cgame initialization, never during main loop
	CA_PRIMED,			// got gamestate, waiting for first frame
	CA_ACTIVE,			// game views should be displayed
	CA_CINEMATIC		// playing a cinematic or a static pic, not connected to a server
} connstate_t;

typedef struct SSkinGoreData_s
{
	vec3_t			angles;
	vec3_t			position;
	int64_t		currentTime;
	int				entNum;
	vec3_t			rayDirection;	// in world space
	vec3_t			hitLocation;	// in world space
	vec3_t			scale;
	float			SSize;			// size of splotch in the S texture direction in world units
	float			TSize;			// size of splotch in the T texture direction in world units
	float			theta;			// angle to rotate the splotch
	vec3_t			uaxis;			//mark direction
	float			depthStart;		// limit marks begin depth
	float			depthEnd;		// depth to stop making marks

	bool			useTheta;
	bool			frontFaces;
	bool			backFaces;
	bool			fadeRGB; //specify fade method to modify RGB (by default, the alpha is set instead)

	// growing stuff
	int64_t		growDuration;			// time over which we want this to scale up, set to -1 for no scaling
	float			goreScaleStartFraction; // fraction of the final size at which we want the gore to initially appear

	//qboolean		baseModelOnly;
	int64_t		lifeTime;				// effect expires after this amount of time
	int				firstModel;				// which model to start the gore on (can skip the first)
	int64_t		fadeOutTime;			//specify the duration of fading, from the lifeTime (e.g. 3000 will start fading 3 seconds before removal and be faded entirely by removal)
	vec4_t			tint;					// ENG-54: optional RGBA tint (all zero => default white {1,1,1,1})

	int				shader; // shader handle

	int				myIndex; // used internally

} SSkinGoreData;

//rww - used for my ik stuff (ported directly from mp)
typedef struct
{
	vec3_t angles;
	vec3_t position;
	vec3_t scale;
	vec3_t velocity;
	int	me;
} sharedRagDollUpdateParams_t;

//rww - update parms for ik bone stuff
typedef struct
{
	char boneName[512]; //name of bone
	vec3_t desiredOrigin; //world coordinate that this bone should be attempting to reach
	vec3_t origin; //world coordinate of the entity who owns the g2 instance that owns the bone
	float movementSpeed; //how fast the bone should move toward the destination
} sharedIKMoveParams_t;


typedef struct
{
	vec3_t pcjMins; //ik joint limit
	vec3_t pcjMaxs; //ik joint limit
	vec3_t origin; //origin of caller
	vec3_t angles; //angles of caller
	vec3_t scale; //scale of caller
	float radius; //bone rad
	int64_t blendTime; //bone blend time
	int pcjOverrides; //override ik bone flags
	int startFrame; //base pose start
	int endFrame; //base pose end
	qboolean forceAnimOnBone; //if the bone already has these start/end frames it is normally left alone, so that IK can be entered smoothly on the current animation; this restarts it regardless
} sharedSetBoneIKStateParams_t;

enum sharedEIKMoveState
{
	IKS_NONE = 0,
	IKS_DYNAMIC
};

/*
========================================================================

String ID Tables

========================================================================
*/
typedef struct stringID_table_s
{
	const char	*name;
	int		id;
} stringID_table_t;

int GetIDForString ( const stringID_table_t *table, const char *string );
const char *GetStringForID( const stringID_table_t *table, int id );

// The name of an animation, for a diagnostic print, WITHOUT subscripting the
// table by the enumerator. animTableOutcast[anim].name is correct only while
// the table is dense AND in enum order, which is true today and stops being
// true the moment the two games' anims.h become one union - see CI-34. Every
// caller of this is inside a Com_Printf or gi.Printf, so it never returns NULL:
// a null pointer through %s is undefined behaviour, and a wrong animation name
// in a debug line is not worth a crash.
const char *Anim_NameForID( const stringID_table_t *table, int id );

#define iSG_COMMENT_SIZE		64

// How much SG_GetSaveGameComment writes into its map-name argument, and it
// writes exactly this much rather than up to it. It lived as a private define
// inside sv_savegame.cpp, which meant no caller could see the size it was
// required to supply: a caller that passed MAX_QPATH got 960 bytes of its own
// stack overwritten, and what that looked like was a directory listing that
// held one file name and three empty strings.
#define iSG_MAPCMD_SIZE			MAX_TOKEN_CHARS



/*
Ghoul2 Insert Start
*/

// For ghoul2 axis use

enum Eorientations
{
	ORIGIN = 0,
	POSITIVE_X,
	POSITIVE_Z,
	POSITIVE_Y,
	NEGATIVE_X,
	NEGATIVE_Z,
	NEGATIVE_Y
};
/*
Ghoul2 Insert End
*/

#define MAX_PARSEFILES	16
typedef struct parseData_s
{
	char	fileName[MAX_QPATH];			// Name of current file being read in
	int		com_lines;						// Number of lines read in
	int		com_tokenline;
	const char	*bufferStart;					// Start address of buffer holding data that was read in
	const char	*bufferCurrent;					// Where data is currently being parsed from buffer
} parseData_t;

//JFLCALLOUT include
//changed to array
extern parseData_t  parseData[];
extern int parseDataCount;


// cinematic states
typedef enum {
	FMV_IDLE,
	FMV_PLAY,		// play
	FMV_EOF,		// all other conditions, i.e. stop/EOF/abort
	FMV_ID_BLT,
	FMV_ID_IDLE,
	FMV_LOOPED,
	FMV_ID_WAIT
} e_status;


// define the new memory tags for the zone, used by all modules now
//
#define TAGDEF(blah) TAG_ ## blah
enum {
	#include "tags.h"
};
using memtag_t = unsigned int;

// stuff to help out during development process, force reloading/uncacheing of certain filetypes...
//
typedef enum
{
	eForceReload_NOTHING,
	eForceReload_BSP,
	eForceReload_MODELS,
	eForceReload_ALL

} ForceReload_e;

qboolean Q_InBitflags( const uint32_t *bits, int index, uint32_t bitsPerByte );
void Q_AddToBitflags( uint32_t *bits, int index, uint32_t bitsPerByte );
void Q_RemoveFromBitflags( uint32_t *bits, int index, uint32_t bitsPerByte );

using cmpFunc_t = int (*)(const void *, const void *);

void *Q_LinearSearch( const void *key, const void *ptr, size_t count,
	size_t size, cmpFunc_t cmp );

// Encode a Unicode code point as UTF-8 into out[5] (NUL-terminated).
// Returns byte count written (1..4). Shared by engine and game modules (FIX-56).
int Q_UTF8Encode( char *out, uint32_t cp );

#define DF3_Q_SHARED_COMPLETE 1

#endif	// __Q_SHARED_H
