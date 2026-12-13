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

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// A header of nothing but declarations, so the merge costs nothing at run time
// and the reasoning is the same as teams.h: a declaration with no reference
// reaches no linker. Academy's copy is the base, and most of the diff between
// the two was the order the lines were written in.
//
// WHAT OUTCAST GAINS, and none of it is code: WP_Concussion, WP_FireNoghriStick,
// WP_FireTuskenRifle and WP_FireTurboLaserMissile are Academy's weapons, and
// G_HasKnockdownAnims lives in Academy's bg_panimate.cpp. Outcast now names five
// functions it does not define, which is legal and emits nothing; the link guard
// (-Wl,--no-undefined) fires on a symbol that is REFERENCED, and nothing in
// Outcast references these.
//
// WHAT BOTH LOSE: WP_prox_mine_think and laserTrapThink were declared in
// Outcast's copy and defined in NEITHER game - dead declarations Academy had
// already dropped.
//
// AND ONE OUTCAST GAINS FOR REAL: charge_stick. It is defined in
// src/game/common/game/wp_det_pack.cpp, and Outcast's g_functions.cpp names it in a
// TOUCHCASE, so Outcast was reaching it without a declaration in this header.
extern vec3_t	forwardVec, vrightVec, up;
extern vec3_t	muzzle;

void WP_TraceSetStart( const gentity_t *ent, vec3_t start, const vec3_t mins, const vec3_t maxs );
gentity_t *CreateMissile( vec3_t org, vec3_t dir, float vel, int life, gentity_t *owner, qboolean altFire = qfalse );
void WP_Stick( gentity_t *missile, trace_t *trace, float fudge_distance = 0.0f );
void WP_Explode( gentity_t *self );
void WP_ExplosiveDie( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int meansOfDeath,int dFlags,int hitLoc );

void drop_charge(gentity_t *ent, vec3_t start, vec3_t dir);
void ViewHeightFix( const gentity_t * const ent );
qboolean LogAccuracyHit( gentity_t *target, gentity_t *attacker );
extern qboolean G_BoxInBounds( const vec3_t point, const vec3_t mins, const vec3_t maxs, const vec3_t boundsMins, const vec3_t boundsMaxs );
extern qboolean Jedi_DodgeEvasion( gentity_t *self, gentity_t *shooter, trace_t *tr, int hitLoc );
extern qboolean PM_DroidMelee( int npc_class );
extern void G_Knockdown( gentity_t *self, gentity_t *attacker, const vec3_t pushDir, float strength, qboolean breakSaberLock );
extern qboolean G_HasKnockdownAnims( gentity_t *ent );

extern gentity_t *ent_list[MAX_GENTITIES];

extern int g_rocketLockEntNum;
extern int64_t g_rocketLockTime;
extern int64_t	g_rocketSlackTime;

int G_GetHitLocFromTrace( trace_t *trace, int mod );

// Specific weapon functions

void WP_ATSTMainFire( gentity_t *ent );
void WP_ATSTSideAltFire( gentity_t *ent );
void WP_ATSTSideFire( gentity_t *ent );
void WP_FireBryarPistol( gentity_t *ent, qboolean alt_fire );
void WP_FireBlasterMissile( gentity_t *ent, vec3_t start, vec3_t dir, qboolean altFire );
void WP_FireBlaster( gentity_t *ent, qboolean alt_fire );
void WP_BotLaser( gentity_t *ent );
void WP_FireBowcaster( gentity_t *ent, qboolean alt_fire );
void WP_Concussion( gentity_t *ent, qboolean alt_fire );
void WP_FireDEMP2( gentity_t *ent, qboolean alt_fire );
void charge_stick( gentity_t *self, gentity_t *other, trace_t *trace );
void WP_FireDetPack( gentity_t *ent, qboolean alt_fire );
void WP_FireDisruptor( gentity_t *ent, qboolean alt_fire );
void WP_FireTurboLaserMissile( gentity_t *ent, vec3_t start, vec3_t dir );
void WP_EmplacedFire( gentity_t *ent );
void prox_mine_think( gentity_t *ent );
void prox_mine_stick( gentity_t *self, gentity_t *other, trace_t *trace );
void WP_FireFlechette( gentity_t *ent, qboolean alt_fire );
void WP_Melee( gentity_t *ent );
void WP_FireNoghriStick( gentity_t *ent );
void WP_FireRepeater( gentity_t *ent, qboolean alt_fire );
void rocketThink( gentity_t *ent );
void WP_FireRocket( gentity_t *ent, qboolean alt_fire );
void WP_FireStunBaton( gentity_t *ent, qboolean alt_fire );
void thermalDetonatorExplode( gentity_t *ent );
void thermal_die( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int mod, int dFlags, int hitLoc );
qboolean WP_LobFire( gentity_t *self, vec3_t start, vec3_t target, vec3_t mins, vec3_t maxs, int clipmask,
				vec3_t velocity, qboolean tracePath, int ignoreEntNum, int enemyNum,
				float minSpeed = 0, float maxSpeed = 0, float idealSpeed = 0, qboolean mustHit = qfalse );
void WP_ThermalThink( gentity_t *ent );
gentity_t *WP_FireThermalDetonator( gentity_t *ent, qboolean alt_fire );
gentity_t *WP_DropThermal( gentity_t *ent );
void touchLaserTrap( gentity_t *ent, gentity_t *other, trace_t *trace );
void CreateLaserTrap( gentity_t *laserTrap, vec3_t start, gentity_t *owner );
void WP_PlaceLaserTrap( gentity_t *ent, qboolean alt_fire );
void WP_FireTuskenRifle( gentity_t *ent );