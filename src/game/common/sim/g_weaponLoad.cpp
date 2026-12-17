/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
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

// g_weaponLoad.cpp
// fills in memory struct with ext_dat\weapons.dat

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// ARC-99. 437 disagreeing lines of 1397 against 1453, and about 290 of them are
// SPACES: Outcast's six default tables are aligned with spaces and Academy's
// with tabs, and Academy writes 0.0f where Outcast writes 0 in the two float
// tables. Compared by VALUE rather than by line - all six tables parsed and the
// numbers held against each other - the six agree entry for entry, 29 of 29,
// every one. Not one weapon's default damage, splash or radius differs between
// the games. That is a measurement and not an impression; it is what made this
// pair safe to take.
//
// What is left after the whitespace is data, and it goes to the per-game
// g_weaponLoad_table.h:
//
// THE NAME A GAME'S weapons.dat USES FOR A SLOT. Outcast's file was written for
// JK2, where the player's starting gun is called the Bryar pistol and sits in
// the slot the unified weapon_t calls WP_BLASTER_PISTOL. ARC-12 settled this
// when it made one weapon_t for both games - the commit is called "the pistols
// that had swapped names" - and the translation is Outcast's, deliberate, and
// fills BOTH slots. It nearly got "found" again as a bug on 15 September, which
// is habit eight: ask whether a divergence is ours before deciding it.
//
// THREE ENTRIES IN THE EFFECT TABLE. FX_ConcProjectileThink,
// FX_TuskenShotProjectileThink and FX_NoghriShotProjectileThink are Academy's
// and the linker wants them, so they sit in Academy's table and Outcast's is
// empty - the arrangement from g_svcmds at ARC-89 and g_functions at ARC-95.
//
// THE RETAIL NAME IN THE "weapons.dat is missing" ERROR. That message is ours,
// and it names the game whose INSTALLATION the player should check, which is a
// statement about a folder on their disk and stays the retail name - see
// src/core/titles.h on why those are not renamed. One macro per game.
//
// One thing was decided rather than moved: the bound on a parsed integer is
// Academy's 200 and not Outcast's 100. It is a sanity check on a field neither
// game's data comes close to filling, and two different numbers for the same
// check in the same parser is the kind of difference that has no owner.

// this is excluded from PCH usage 'cos it looks kinda scary to me, being game and ui.... -Ste
#include "sim/g_local.h"
#include "sim/g_weaponLoad_table.h"
#include "sim/dfscript_tables.h"

#include <cstdlib>

typedef struct {
	const char	*name;
	void	(*func)(centity_t *cent, const struct weaponInfo_s *weapon );
} func_t;

// Bryar
void FX_BryarProjectileThink(  centity_t *cent, const struct weaponInfo_s *weapon );
void FX_BryarAltProjectileThink(  centity_t *cent, const struct weaponInfo_s *weapon );

// Blaster
void FX_BlasterProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_BlasterAltFireThink( centity_t *cent, const struct weaponInfo_s *weapon );

// Bowcaster
void FX_BowcasterProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// Heavy Repeater
void FX_RepeaterProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_RepeaterAltProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// DEMP2
void FX_DEMP2_ProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_DEMP2_AltProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// Golan Arms Flechette
void FX_FlechetteProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_FlechetteAltProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// Personal Rocket Launcher
void FX_RocketProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_RocketAltProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// Emplaced weapon
void FX_EmplacedProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// Turret weapon
void FX_TurretProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// ATST Main weapon
void FX_ATSTMainProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// ATST Side weapons
void FX_ATSTSideMainProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_ATSTSideAltProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// Concussion rifle, Tusken rifle, Noghri stick
void FX_ConcProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_TuskenShotProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_NoghriShotProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

// Table used to attach an extern missile function string to the actual cgame function
func_t	funcs[] = {
	{"bryar_func",			FX_BryarProjectileThink},
	{"bryar_alt_func",		FX_BryarAltProjectileThink},
	{"blaster_func",		FX_BlasterProjectileThink},
	{"blaster_alt_func",	FX_BlasterAltFireThink},
	{"bowcaster_func",		FX_BowcasterProjectileThink},
	{"repeater_func",		FX_RepeaterProjectileThink},
	{"repeater_alt_func",	FX_RepeaterAltProjectileThink},
	{"demp2_func",			FX_DEMP2_ProjectileThink},
	{"demp2_alt_func",		FX_DEMP2_AltProjectileThink},
	{"flechette_func",		FX_FlechetteProjectileThink},
	{"flechette_alt_func",	FX_FlechetteAltProjectileThink},
	{"rocket_func",			FX_RocketProjectileThink},
	{"rocket_alt_func",		FX_RocketAltProjectileThink},
	{"emplaced_func",		FX_EmplacedProjectileThink},
	{"turret_func",			FX_TurretProjectileThink},
	{"atstmain_func",		FX_ATSTMainProjectileThink},
	{"atst_side_alt_func",	FX_ATSTSideAltProjectileThink},
	{"atst_side_main_func",	FX_ATSTSideMainProjectileThink},
	{"conc_func",			FX_ConcProjectileThink},
	{"tusk_shot_func",		FX_TuskenShotProjectileThink},
	{"noghri_shot_func",	FX_NoghriShotProjectileThink},
	{NULL,					NULL}
};

// This is used as a fallback for each new field, in case weapons.dfscript omits damage.
const int defaultDamage[] = {
	0,							// WP_NONE
	0,							// WP_SABER				// handled elsewhere
	BRYAR_PISTOL_DAMAGE,		// WP_BLASTER_PISTOL
	BLASTER_DAMAGE,				// WP_BLASTER
	DISRUPTOR_MAIN_DAMAGE,		// WP_DISRUPTOR
	BOWCASTER_DAMAGE,			// WP_BOWCASTER
	REPEATER_DAMAGE,			// WP_REPEATER
	DEMP2_DAMAGE,				// WP_DEMP2
	FLECHETTE_DAMAGE,			// WP_FLECHETTE
	ROCKET_DAMAGE,				// WP_ROCKET_LAUNCHER
	TD_DAMAGE,					// WP_THERMAL
	LT_DAMAGE,					// WP_TRIP_MINE
	FLECHETTE_MINE_DAMAGE,		// WP_DET_PACK			// HACK, this is what the code sez.
	CONC_DAMAGE,				// WP_CONCUSSION

	0,							// WP_MELEE				// handled by the melee attack function

	ATST_MAIN_DAMAGE,			// WP_ATST_MAIN
	ATST_SIDE_MAIN_DAMAGE,		// WP_ATST_SIDE

	STUN_BATON_DAMAGE,			// WP_STUN_BATON

	BRYAR_PISTOL_DAMAGE,		// WP_BRYAR_PISTOL
	EMPLACED_DAMAGE,			// WP_EMPLACED_GUN
	BRYAR_PISTOL_DAMAGE,		// WP_BOT_LASER
	0,							// WP_TURRET			// handled elsewhere
	EMPLACED_DAMAGE,			// WP_TIE_FIGHTER
	EMPLACED_DAMAGE,			// WP_RAPID_FIRE_CONC,

	BRYAR_PISTOL_DAMAGE,		// WP_JAWA
	0,							// WP_TUSKEN_RIFLE
	0,							// WP_TUSKEN_STAFF
	0,							// WP_SCEPTER
	0,							// WP_NOGHRI_STICK
};

const int defaultAltDamage[] = {
	0,						// WP_NONE
	0,						// WP_SABER					// handled elsewhere
	BRYAR_PISTOL_DAMAGE,	// WP_BLASTER_PISTOL
	BLASTER_DAMAGE,			// WP_BLASTER
	DISRUPTOR_ALT_DAMAGE,	// WP_DISRUPTOR
	BOWCASTER_DAMAGE,		// WP_BOWCASTER
	REPEATER_ALT_DAMAGE,	// WP_REPEATER
	DEMP2_ALT_DAMAGE,		// WP_DEMP2
	FLECHETTE_ALT_DAMAGE,	// WP_FLECHETTE
	ROCKET_DAMAGE,			// WP_ROCKET_LAUNCHER
	TD_ALT_DAMAGE,			// WP_THERMAL
	LT_DAMAGE,				// WP_TRIP_MINE
	FLECHETTE_MINE_DAMAGE,	// WP_DET_PACK				// HACK, this is what the code sez.
	CONC_ALT_DAMAGE,		// WP_CONCUSSION

	0,						// WP_MELEE					// handled by the melee attack function

	ATST_MAIN_DAMAGE,		// WP_ATST_MAIN
	ATST_SIDE_ALT_DAMAGE,	// WP_ATST_SIDE

	STUN_BATON_ALT_DAMAGE,	// WP_STUN_BATON

	BRYAR_PISTOL_DAMAGE,	// WP_BRYAR_PISTOL
	EMPLACED_DAMAGE,		// WP_EMPLACED_GUN
	BRYAR_PISTOL_DAMAGE,	// WP_BOT_LASER
	0,						// WP_TURRET				// handled elsewhere
	EMPLACED_DAMAGE,		// WP_TIE_FIGHTER
	0,						// WP_RAPID_FIRE_CONC		// repeater alt damage is used instead

	BRYAR_PISTOL_DAMAGE,	// WP_JAWA
	0,						// WP_TUSKEN_RIFLE
	0,						// WP_TUSKEN_STAFF
	0,						// WP_SCEPTER
	0,						// WP_NOGHRI_STICK
};

const int defaultSplashDamage[] = {
	0,								// WP_NONE
	0,								// WP_SABER
	0,								// WP_BLASTER_PISTOL
	0,								// WP_BLASTER
	0,								// WP_DISRUPTOR
	BOWCASTER_SPLASH_DAMAGE,		// WP_BOWCASTER
	0,								// WP_REPEATER
	0,								// WP_DEMP2
	0,								// WP_FLECHETTE
	ROCKET_SPLASH_DAMAGE,			// WP_ROCKET_LAUNCHER
	TD_SPLASH_DAM,					// WP_THERMAL
	LT_SPLASH_DAM,					// WP_TRIP_MINE
	FLECHETTE_MINE_SPLASH_DAMAGE,	// WP_DET_PACK		// HACK, this is what the code sez.
	CONC_SPLASH_DAMAGE,				// WP_CONCUSSION

	0,								// WP_MELEE

	0,								// WP_ATST_MAIN
	ATST_SIDE_MAIN_SPLASH_DAMAGE,	// WP_ATST_SIDE

	0,								// WP_STUN_BATON

	0,								// WP_BRYAR_PISTOL
	0,								// WP_EMPLACED_GUN
	0,								// WP_BOT_LASER
	0,								// WP_TURRET
	0,								// WP_TIE_FIGHTER
	0,								// WP_RAPID_FIRE_CONC

	0,								// WP_JAWA
	0,								// WP_TUSKEN_RIFLE
	0,								// WP_TUSKEN_STAFF
	0,								// WP_SCEPTER
	0,								// WP_NOGHRI_STICK
};

const float defaultSplashRadius[] = {
	0.0f,							// WP_NONE
	0.0f,							// WP_SABER
	0.0f,							// WP_BLASTER_PISTOL
	0.0f,							// WP_BLASTER
	0.0f,							// WP_DISRUPTOR
	BOWCASTER_SPLASH_RADIUS,		// WP_BOWCASTER
	0.0f,							// WP_REPEATER
	0.0f,							// WP_DEMP2
	0.0f,							// WP_FLECHETTE
	ROCKET_SPLASH_RADIUS,			// WP_ROCKET_LAUNCHER
	TD_SPLASH_RAD,					// WP_THERMAL
	LT_SPLASH_RAD,					// WP_TRIP_MINE
	FLECHETTE_MINE_SPLASH_RADIUS,	// WP_DET_PACK		// HACK, this is what the code sez.
	CONC_SPLASH_RADIUS,				// WP_CONCUSSION

	0.0f,							// WP_MELEE

	0.0f,							// WP_ATST_MAIN
	ATST_SIDE_MAIN_SPLASH_RADIUS,	// WP_ATST_SIDE

	0.0f,							// WP_STUN_BATON

	0.0f,							// WP_BRYAR_PISTOL
	0.0f,							// WP_EMPLACED_GUN
	0.0f,							// WP_BOT_LASER
	0.0f,							// WP_TURRET
	0.0f,							// WP_TIE_FIGHTER
	0.0f,							// WP_RAPID_FIRE_CONC

	0.0f,							// WP_JAWA
	0.0f,							// WP_TUSKEN_RIFLE
	0.0f,							// WP_TUSKEN_STAFF
	0.0f,							// WP_SCEPTER
	0.0f,							// WP_NOGHRI_STICK
};

const int defaultAltSplashDamage[] = {
	0,								// WP_NONE
	0,								// WP_SABER			// handled elsewhere
	0,								// WP_BLASTER_PISTOL
	0,								// WP_BLASTER
	0,								// WP_DISRUPTOR
	BOWCASTER_SPLASH_DAMAGE,		// WP_BOWCASTER
	REPEATER_ALT_SPLASH_DAMAGE,		// WP_REPEATER
	DEMP2_ALT_DAMAGE,				// WP_DEMP2
	FLECHETTE_ALT_SPLASH_DAM,		// WP_FLECHETTE
	ROCKET_SPLASH_DAMAGE,			// WP_ROCKET_LAUNCHER
	TD_ALT_SPLASH_DAM,				// WP_THERMAL
	TD_ALT_SPLASH_DAM,				// WP_TRIP_MINE
	FLECHETTE_MINE_SPLASH_DAMAGE,	// WP_DET_PACK		// HACK, this is what the code sez.
	0,								// WP_CONCUSSION

	0,								// WP_MELEE			// handled by the melee attack function

	0,								// WP_ATST_MAIN
	ATST_SIDE_ALT_SPLASH_DAMAGE,	// WP_ATST_SIDE

	0,								// WP_STUN_BATON

	0,								// WP_BRYAR_PISTOL
	0,								// WP_EMPLACED_GUN
	0,								// WP_BOT_LASER
	0,								// WP_TURRET		// handled elsewhere
	0,								// WP_TIE_FIGHTER
	0,								// WP_RAPID_FIRE_CONC

	0,								// WP_JAWA
	0,								// WP_TUSKEN_RIFLE
	0,								// WP_TUSKEN_STAFF
	0,								// WP_SCEPTER
	0,								// WP_NOGHRI_STICK
};

const float defaultAltSplashRadius[] = {
	0.0f,							// WP_NONE
	0.0f,							// WP_SABER		// handled elsewhere
	0.0f,							// WP_BLASTER_PISTOL
	0.0f,							// WP_BLASTER
	0.0f,							// WP_DISRUPTOR
	BOWCASTER_SPLASH_RADIUS,		// WP_BOWCASTER
	REPEATER_ALT_SPLASH_RADIUS,		// WP_REPEATER
	DEMP2_ALT_SPLASHRADIUS,			// WP_DEMP2
	FLECHETTE_ALT_SPLASH_RAD,		// WP_FLECHETTE
	ROCKET_SPLASH_RADIUS,			// WP_ROCKET_LAUNCHER
	TD_ALT_SPLASH_RAD,				// WP_THERMAL
	LT_SPLASH_RAD,					// WP_TRIP_MINE
	FLECHETTE_ALT_SPLASH_RAD,		// WP_DET_PACK		// HACK, this is what the code sez.
	0.0f,							// WP_CONCUSSION

	0.0f,							// WP_MELEE			// handled by the melee attack function

	0.0f,							// WP_ATST_MAIN
	ATST_SIDE_ALT_SPLASH_RADIUS,	// WP_ATST_SIDE

	0.0f,							// WP_STUN_BATON

	0.0f,							// WP_BRYAR_PISTOL
	0.0f,							// WP_EMPLACED_GUN
	0.0f,							// WP_BOT_LASER
	0.0f,							// WP_TURRET		// handled elsewhere
	0.0f,							// WP_TIE_FIGHTER
	0.0f,							// WP_RAPID_FIRE_CONC

	0.0f,							// WP_JAWA
	0.0f,							// WP_TUSKEN_RIFLE
	0.0f,							// WP_TUSKEN_STAFF
	0.0f,							// WP_SCEPTER
	0.0f,							// WP_NOGHRI_STICK
};

// ARC-06: the six tables above are indexed by weapon_t and NOTHING said so.
//
// Each is written without a size, so the initialiser decides how long it is, and
// every read of them is defaultDamage[weaponNum]. A table one entry short is not
// a compile error and not a crash - it is a read past the end that returns
// whatever follows in the data segment, for one weapon, quietly. The comments at
// the end of each line name the weapon they belong to, which is the only thing
// that has been keeping them honest for twenty years.
//
// This is the same hazard as ClassNames and the same cure. It matters more now
// than it did last week: ARC-06 is going to RENUMBER weapon_t so that the two
// games agree, and reordering six positional tables in lockstep is exactly the
// operation these assertions exist to catch.

static_assert( sizeof( defaultDamage ) / sizeof( defaultDamage[0] ) == WP_NUM_WEAPONS,
	"defaultDamage is indexed by weapon_t; a missing entry is a read past the end" );

static_assert( sizeof( defaultAltDamage ) / sizeof( defaultAltDamage[0] ) == WP_NUM_WEAPONS,
	"defaultAltDamage is indexed by weapon_t; a missing entry is a read past the end" );

static_assert( sizeof( defaultSplashDamage ) / sizeof( defaultSplashDamage[0] ) == WP_NUM_WEAPONS,
	"defaultSplashDamage is indexed by weapon_t; a missing entry is a read past the end" );

static_assert( sizeof( defaultSplashRadius ) / sizeof( defaultSplashRadius[0] ) == WP_NUM_WEAPONS,
	"defaultSplashRadius is indexed by weapon_t; a missing entry is a read past the end" );

static_assert( sizeof( defaultAltSplashDamage ) / sizeof( defaultAltSplashDamage[0] ) == WP_NUM_WEAPONS,
	"defaultAltSplashDamage is indexed by weapon_t; a missing entry is a read past the end" );

static_assert( sizeof( defaultAltSplashRadius ) / sizeof( defaultAltSplashRadius[0] ) == WP_NUM_WEAPONS,
	"defaultAltSplashRadius is indexed by weapon_t; a missing entry is a read past the end" );

weaponData_t weaponData[WP_NUM_WEAPONS];
ammoData_t ammoData[AMMO_MAX];

namespace {

struct NamedInt {
	const char *name;
	int value;
};

const NamedInt kWeaponSlotNames[] = {
	{ "WP_NONE",            WP_NONE },
	{ "WP_SABER",           WP_SABER },
	{ "WP_BLASTER_PISTOL",  WP_BLASTER_PISTOL },
	{ "WP_BRYAR_PISTOL",    WP_BRYAR_PISTOL },
	{ "WP_BLASTER",         WP_BLASTER },
	{ "WP_DISRUPTOR",       WP_DISRUPTOR },
	{ "WP_BOWCASTER",       WP_BOWCASTER },
	{ "WP_REPEATER",        WP_REPEATER },
	{ "WP_DEMP2",           WP_DEMP2 },
	{ "WP_FLECHETTE",       WP_FLECHETTE },
	{ "WP_ROCKET_LAUNCHER", WP_ROCKET_LAUNCHER },
	{ "WP_CONCUSSION",      WP_CONCUSSION },
	{ "WP_THERMAL",         WP_THERMAL },
	{ "WP_TRIP_MINE",       WP_TRIP_MINE },
	{ "WP_DET_PACK",        WP_DET_PACK },
	{ "WP_STUN_BATON",      WP_STUN_BATON },
	{ "WP_BOT_LASER",       WP_BOT_LASER },
	{ "WP_EMPLACED_GUN",    WP_EMPLACED_GUN },
	{ "WP_MELEE",           WP_MELEE },
	{ "WP_TURRET",          WP_TURRET },
	{ "WP_ATST_MAIN",       WP_ATST_MAIN },
	{ "WP_ATST_SIDE",       WP_ATST_SIDE },
	{ "WP_TIE_FIGHTER",     WP_TIE_FIGHTER },
	{ "WP_RAPID_FIRE_CONC", WP_RAPID_FIRE_CONC },
	{ "WP_JAWA",            WP_JAWA },
	{ "WP_TUSKEN_RIFLE",    WP_TUSKEN_RIFLE },
	{ "WP_TUSKEN_STAFF",    WP_TUSKEN_STAFF },
	{ "WP_SCEPTER",         WP_SCEPTER },
	{ "WP_NOGHRI_STICK",    WP_NOGHRI_STICK },
};

const NamedInt kAmmoSlotNames[] = {
	{ "AMMO_NONE",        AMMO_NONE },
	{ "AMMO_FORCE",       AMMO_FORCE },
	{ "AMMO_BLASTER",     AMMO_BLASTER },
	{ "AMMO_POWERCELL",   AMMO_POWERCELL },
	{ "AMMO_METAL_BOLTS", AMMO_METAL_BOLTS },
	{ "AMMO_ROCKETS",     AMMO_ROCKETS },
	{ "AMMO_EMPLACED",    AMMO_EMPLACED },
	{ "AMMO_THERMAL",     AMMO_THERMAL },
	{ "AMMO_TRIPMINE",    AMMO_TRIPMINE },
	{ "AMMO_DETPACK",     AMMO_DETPACK },
};

bool LookupWeaponSlot( const char *name, int &out )
{
	if ( G_WeaponNumForPerGameName( name, &out ) ) {
		return true;
	}
	for ( const NamedInt &e : kWeaponSlotNames ) {
		if ( !Q_stricmp( name, e.name ) ) {
			out = e.value;
			return true;
		}
	}
	return false;
}

bool LookupAmmoSlot( const char *name, int &out )
{
	if ( !name || !name[0] ) {
		return false;
	}
	for ( const NamedInt &e : kAmmoSlotNames ) {
		if ( !Q_stricmp( name, e.name ) ) {
			out = e.value;
			return true;
		}
	}
	if ( !Q_stricmp( name, "none" ) ) {
		out = AMMO_NONE;
		return true;
	}
	char *end = nullptr;
	const long v = std::strtol( name, &end, 10 );
	if ( end && end != name && *end == '\0' && v >= AMMO_NONE && v < AMMO_MAX ) {
		out = static_cast<int>( v );
		return true;
	}
	return false;
}

void *LookupProjectileFunc( const char *name )
{
	for ( func_t *s = funcs; s->name; ++s ) {
		if ( !Q_stricmp( s->name, name ) ) {
			return (void *)s->func;
		}
	}
	return nullptr;
}

} // namespace

// Bound macro satisfying tools/ci/check_dat_bounds.py: every warning tests
// strlen(src) >= sizeof(dst) and the copy beside it uses sizeof(dst).
#define WP_COPY_STR( dst, srcStr, fieldLabel ) \
	do { \
		if ( !(srcStr).empty() ) { \
			const char *wpStr = (srcStr).c_str(); \
			if ( strlen( wpStr ) >= sizeof( dst ) ) { \
				gi.Printf( S_COLOR_YELLOW "WARNING: %s too long in weapons.dfscript '%s'\n", fieldLabel, wpStr ); \
			} \
			Q_strncpyz( dst, wpStr, sizeof( dst ) ); \
		} \
	} while ( 0 )

void WP_LoadWeaponParms( void )
{
	char *buffer = NULL;
	const int len = gi.FS_ReadFile( "weapons.dfscript", (void **)&buffer );
	if ( len <= 0 || !buffer ) {
		Com_Error( ERR_FATAL,
			"weapons.dfscript is missing.\n"
			"It is the DF3 weapon and ammo table - rate of fire, range, ammo, icons and models -\n"
			"and the game has no compiled-in copy of it." );
	}

	std::vector<df3::tables::WeaponRecord> weapons;
	std::vector<df3::tables::AmmoRecord> ammoList;
	std::string err;
	const bool ok = df3::tables::ParseWeaponsDfscript( buffer, (size_t)len, "weapons.dfscript", weapons, ammoList, err );
	gi.FS_FreeFile( buffer );
	if ( !ok ) {
		Com_Error( ERR_FATAL, "Invalid weapons.dfscript: %s", err.c_str() );
	}

	memset( weaponData, 0, sizeof( weaponData ) );
	memset( ammoData, 0, sizeof( ammoData ) );

	for ( int i = 0; i < WP_NUM_WEAPONS; ++i ) {
		weaponData[i].damage = defaultDamage[i];
		weaponData[i].altDamage = defaultAltDamage[i];
		weaponData[i].splashDamage = defaultSplashDamage[i];
		weaponData[i].altSplashDamage = defaultAltSplashDamage[i];
		weaponData[i].splashRadius = defaultSplashRadius[i];
		weaponData[i].altSplashRadius = defaultAltSplashRadius[i];
	}

	for ( const df3::tables::WeaponRecord &rec : weapons ) {
		int wn = 0;
		if ( !LookupWeaponSlot( rec.slot.c_str(), wn ) || wn < 0 || wn >= WP_NUM_WEAPONS ) {
			gi.Printf( S_COLOR_YELLOW "WARNING: bad weapon slot in weapons.dfscript '%s'\n", rec.slot.c_str() );
			continue;
		}
		weaponData_t &wd = weaponData[wn];
		WP_COPY_STR( wd.classname,          rec.classname,          "weaponclass" );
		WP_COPY_STR( wd.weaponMdl,          rec.model,              "weaponMdl" );
		WP_COPY_STR( wd.weaponIcon,         rec.icon,               "weaponIcon" );
		WP_COPY_STR( wd.selectSnd,          rec.selectSound,        "selectSnd" );
		WP_COPY_STR( wd.firingSnd,          rec.fireSound,          "firingSnd" );
		WP_COPY_STR( wd.altFiringSnd,       rec.altFireSound,       "altFiringSnd" );
		WP_COPY_STR( wd.stopSnd,            rec.stopSound,          "stopSnd" );
		WP_COPY_STR( wd.chargeSnd,          rec.chargeSound,        "chargeSnd" );
		WP_COPY_STR( wd.altChargeSnd,       rec.altChargeSound,     "altChargeSnd" );
		WP_COPY_STR( wd.missileMdl,         rec.missileModel,       "MissileName" );
		WP_COPY_STR( wd.alt_missileMdl,     rec.altMissileModel,    "AltMissileName" );
		WP_COPY_STR( wd.missileSound,       rec.missileSound,       "MissileSound" );
		WP_COPY_STR( wd.alt_missileSound,   rec.altMissileSound,    "AltMissileSound" );
		WP_COPY_STR( wd.missileHitSound,    rec.missileHitSound,    "MissileHitSound" );
		WP_COPY_STR( wd.altmissileHitSound, rec.altMissileHitSound, "AltMissileHitSound" );

		if ( !rec.muzzleEffect.empty() ) {
			G_EffectIndex( rec.muzzleEffect.c_str() );
			WP_COPY_STR( wd.mMuzzleEffect, rec.muzzleEffect, "MuzzleEffect" );
		}
		if ( !rec.altMuzzleEffect.empty() ) {
			G_EffectIndex( rec.altMuzzleEffect.c_str() );
			WP_COPY_STR( wd.mAltMuzzleEffect, rec.altMuzzleEffect, "AltMuzzleEffect" );
		}

		if ( !rec.ammo.empty() ) {
			int ammoIdx = AMMO_NONE;
			if ( LookupAmmoSlot( rec.ammo.c_str(), ammoIdx ) ) {
				wd.ammoIndex = ammoIdx;
			} else {
				gi.Printf( S_COLOR_YELLOW "WARNING: bad ammo in weapons.dfscript '%s'\n", rec.ammo.c_str() );
			}
		}
		if ( rec.hasAmmoLow && rec.ammoLow >= 0 && rec.ammoLow <= 200 ) {
			wd.ammoLow = rec.ammoLow;
		}
		if ( rec.hasEnergyPerShot && rec.energyPerShot >= 0 && rec.energyPerShot <= 1000 ) {
			wd.energyPerShot = rec.energyPerShot;
		}
		if ( rec.hasFireTime && rec.fireTime >= 0 && rec.fireTime <= 10000 ) {
			wd.fireTime = rec.fireTime;
		}
		if ( rec.hasRange && rec.range >= 0 && rec.range <= 10000 ) {
			wd.range = rec.range;
		}
		if ( rec.hasAltEnergyPerShot && rec.altEnergyPerShot >= 0 && rec.altEnergyPerShot <= 1000 ) {
			wd.altEnergyPerShot = rec.altEnergyPerShot;
		}
		if ( rec.hasAltFireTime && rec.altFireTime >= 0 && rec.altFireTime <= 10000 ) {
			wd.altFireTime = rec.altFireTime;
		}
		if ( rec.hasAltRange && rec.altRange >= 0 && rec.altRange <= 10000 ) {
			wd.altRange = rec.altRange;
		}
		if ( rec.hasBarrels && rec.barrels >= 0 && rec.barrels <= 4 ) {
			wd.numBarrels = rec.barrels;
		}
		if ( rec.hasMissileLight ) {
			wd.missileDlight = rec.missileLight;
		}
		if ( rec.hasAltMissileLight ) {
			wd.alt_missileDlight = rec.altMissileLight;
		}
		if ( rec.hasMissileLightColor ) {
			for ( int i = 0; i < 3; ++i ) {
				if ( rec.missileLightColor[i] >= 0.0f && rec.missileLightColor[i] <= 1.0f ) {
					wd.missileDlightColor[i] = rec.missileLightColor[i];
				}
			}
		}
		if ( rec.hasAltMissileLightColor ) {
			for ( int i = 0; i < 3; ++i ) {
				if ( rec.altMissileLightColor[i] >= 0.0f && rec.altMissileLightColor[i] <= 1.0f ) {
					wd.alt_missileDlightColor[i] = rec.altMissileLightColor[i];
				}
			}
		}
		if ( !rec.func.empty() ) {
			void *fn = LookupProjectileFunc( rec.func.c_str() );
			if ( fn ) {
				wd.func = fn;
			} else {
				gi.Printf( S_COLOR_YELLOW "WARNING: FuncName '%s' in weapons.dfscript does not exist\n", rec.func.c_str() );
			}
		}
		if ( !rec.altFunc.empty() ) {
			void *fn = LookupProjectileFunc( rec.altFunc.c_str() );
			if ( fn ) {
				wd.altfunc = fn;
			} else {
				gi.Printf( S_COLOR_YELLOW "WARNING: AltFuncName '%s' in weapons.dfscript does not exist\n", rec.altFunc.c_str() );
			}
		}
		// Preserve defaultDamage[wn] when damage is omitted or 0 (migrated weapons.dat).
		if ( rec.hasDamage && rec.damage != 0 ) {
			wd.damage = rec.damage;
		}
		if ( rec.hasAltDamage ) {
			wd.altDamage = rec.altDamage;
		}
		if ( rec.hasSplashDamage ) {
			wd.splashDamage = rec.splashDamage;
		}
		if ( rec.hasSplashRadius ) {
			wd.splashRadius = rec.splashRadius;
		}
		if ( rec.hasAltSplashDamage ) {
			wd.altSplashDamage = rec.altSplashDamage;
		}
		if ( rec.hasAltSplashRadius ) {
			wd.altSplashRadius = rec.altSplashRadius;
		}
	}

	for ( const df3::tables::AmmoRecord &rec : ammoList ) {
		int an = 0;
		if ( !LookupAmmoSlot( rec.slot.c_str(), an ) || an < 0 || an >= AMMO_MAX ) {
			gi.Printf( S_COLOR_YELLOW "WARNING: bad ammo slot in weapons.dfscript '%s'\n", rec.slot.c_str() );
			continue;
		}
		WP_COPY_STR( ammoData[an].icon, rec.icon, "ammoicon" );
		if ( rec.hasMax && rec.max >= 0 && rec.max <= 1000 ) {
			ammoData[an].max = rec.max;
		}
	}
}

#undef WP_COPY_STR
