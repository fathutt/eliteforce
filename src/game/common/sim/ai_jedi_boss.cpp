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


// AI-07: Boss and special-character Jedi AI extracted from AI_Jedi.cpp.
#include "sim/ai_jedi_boss.h"
#include "cgame/cg_local.h"
#include "sim/g_nav.h"
#include "sim/anims.h"
#include "sim/wp_saber.h"
#include "sim/g_game_hooks.h"

extern qboolean G_ValidEnemy( gentity_t *self, gentity_t *enemy );
extern void CG_DrawAlert( vec3_t origin, float rating );
extern void G_AddVoiceEvent( gentity_t *self, int event, int speakDebounceTime );
extern qboolean InFront( vec3_t spot, vec3_t from, vec3_t fromAngles, float threshHold = 0.0f );
extern void G_StartMatrixEffect( gentity_t *ent, int meFlags = 0, int length = 1000, float timeScale = 0.0f, int spinTime = 0 );
extern void ForceJump( gentity_t *self, usercmd_t *ucmd );
extern void NPC_ClearLookTarget( gentity_t *self );
extern void NPC_SetLookTarget( gentity_t *self, int entNum, int64_t clearTime );
extern void NPC_TempLookTarget( gentity_t *self, int lookEntNum, int minLookTime, int maxLookTime );
extern qboolean G_ExpandPointToBBox( vec3_t point, const vec3_t mins, const vec3_t maxs, int ignore, int clipmask );
extern qboolean NPC_CheckEnemyStealth( void );
extern gitem_t	*FindItemForAmmo( ammo_t ammo );
extern void ForceLightning( gentity_t *self );
extern void ForceHeal( gentity_t *self );
extern void ForceRage( gentity_t *self );
extern void ForceProtect( gentity_t *self );
extern void ForceAbsorb( gentity_t *self );
extern qboolean ForceDrain2( gentity_t *self );
extern int WP_MissileBlockForBlock( int saberBlock );
extern qboolean WP_ForcePowerUsable( gentity_t *self, forcePowers_t forcePower, int overrideAmt );
extern qboolean WP_ForcePowerAvailable( gentity_t *self, forcePowers_t forcePower, int overrideAmt );
extern void WP_ForcePowerStop( gentity_t *self, forcePowers_t forcePower );
extern void WP_KnockdownTurret( gentity_t *self, gentity_t *pas );
extern int64_t PM_AnimLength( int index, animNumber_t anim );
extern qboolean PM_SaberInStart( int move );
extern qboolean PM_SaberInSpecialAttack( int anim );
extern qboolean PM_SaberInAttack( int move );
extern qboolean PM_SaberInBounce( int move );
extern qboolean PM_SaberInParry( int move );
extern qboolean PM_SaberInKnockaway( int move );
extern qboolean PM_SaberInBrokenParry( int move );
extern qboolean PM_SaberInDeflect( int move );
extern qboolean PM_SpinningSaberAnim( int anim );
extern qboolean PM_FlippingAnim( int anim );
extern qboolean PM_RollingAnim( int anim );
extern qboolean PM_InKnockDown( playerState_t *ps );
extern qboolean PM_InRoll( playerState_t *ps );
extern qboolean PM_InGetUp( playerState_t *ps );
extern qboolean PM_InSpecialJump( int anim );
extern qboolean PM_SuperBreakWinAnim( int anim );
extern qboolean PM_InOnGroundAnim ( playerState_t *ps );
extern qboolean PM_DodgeAnim( int anim );
extern qboolean PM_DodgeHoldAnim( int anim );
extern qboolean PM_InAirKickingAnim( int anim );
extern qboolean PM_KickingAnim( int anim );
extern qboolean PM_StabDownAnim( int anim );
extern qboolean PM_SuperBreakLoseAnim( int anim );
extern qboolean PM_LockedAnim( int anim );
extern qboolean PM_SaberInKata( saberMoveName_t saberMove );
extern qboolean PM_InRollIgnoreTimer( playerState_t *ps );
extern qboolean PM_PainAnim( int anim );
extern qboolean G_CanKickEntity( gentity_t *self, gentity_t *target );
extern saberMoveName_t G_PickAutoKick( gentity_t *self, gentity_t *enemy, qboolean storeMove );
extern saberMoveName_t G_PickAutoMultiKick( gentity_t *self, qboolean allowSingles, qboolean storeMove );
extern float NPC_EnemyRangeFromBolt( int boltIndex );
extern qboolean WP_SabersCheckLock2( gentity_t *attacker, gentity_t *defender, sabersLockMode_t lockMode );
extern void G_Knockdown( gentity_t *self, gentity_t *attacker, const vec3_t pushDir, float strength, qboolean breakSaberLock );
extern qboolean G_EntIsBreakable( int entityNum, gentity_t *breaker );
extern qboolean G_ClearLineOfSight(const vec3_t point1, const vec3_t point2, int ignore, int clipmask);
extern cvar_t	*g_saberRealisticCombat;
extern cvar_t	*d_slowmodeath;
extern cvar_t	*g_saberNewControlScheme;
extern int parryDebounce[];

void NPC_CultistDestroyer_Precache( void )
{
	G_SoundIndex( "sound/movers/objects/green_beam_lp2.wav" );
	G_EffectIndex( "force/destruction_exp" );
}

void NPC_ShadowTrooper_Precache( void )
{
	RegisterItem( FindItemForAmmo( AMMO_FORCE ) );
	G_SoundIndex( "sound/chars/shadowtrooper/cloak.wav" );
	G_SoundIndex( "sound/chars/shadowtrooper/decloak.wav" );
}

void NPC_Rosh_Dark_Precache( void )
{
	G_EffectIndex( "force/kothos_recharge.efx" );
	G_EffectIndex( "force/kothos_beam.efx" );
}

qboolean Jedi_CultistDestroyer( gentity_t *self )
{
	if ( !self || !self->client )
	{
		return qfalse;
	}
	//FIXME: just make a flag, dude!
	if ( self->client->NPC_class == CLASS_REBORN
		&& self->s.weapon == WP_MELEE
		&& Q_stricmp( "cultist_destroyer", self->NPC_type ) == 0 )
	{
		return qtrue;
	}
	return qfalse;
}

void NPC_TavionScepter_Precache( void )
{
	G_EffectIndex( "scepter/beam_warmup.efx" );
	G_EffectIndex( "scepter/beam.efx" );
	G_EffectIndex( "scepter/slam_warmup.efx" );
	G_EffectIndex( "scepter/slam.efx" );
	G_EffectIndex( "scepter/impact.efx" );
	G_SoundIndex( "sound/weapons/scepter/loop.wav" );
	G_SoundIndex( "sound/weapons/scepter/slam_warmup.wav" );
	G_SoundIndex( "sound/weapons/scepter/beam_warmup.wav" );
}

void NPC_TavionSithSword_Precache( void )
{
	G_EffectIndex( "scepter/recharge.efx" );
	G_EffectIndex( "scepter/invincibility.efx" );
	G_EffectIndex( "scepter/sword.efx" );
	G_SoundIndex( "sound/weapons/scepter/recharge.wav" );
}

void Tavion_ScepterDamage( void )
{
	if ( !NPC->ghoul2.size()
		|| NPC->weaponModel[1] <= 0 )
	{
		return;
	}

	if ( NPC->genericBolt1 != -1 )
	{
		int64_t curTime = (cg.time?cg.time:level.time);
		qboolean hit = qfalse;
		int	lastHit = ENTITYNUM_NONE;
		for ( int64_t time = curTime - DF3_MsToUs( 25 ); time <= curTime + DF3_MsToUs( 25 ) && !hit; time += DF3_MsToUs( 25 ) )
		{
			mdxaBone_t	boltMatrix;
			vec3_t		tip, dir, base, angles={0,NPC->currentAngles[YAW],0};
			trace_t		trace;

			gi.G2API_GetBoltMatrix( NPC->ghoul2, NPC->weaponModel[1],
						NPC->genericBolt1,
						&boltMatrix, angles, NPC->currentOrigin, time,
						nullptr, NPC->s.modelScale );
			gi.G2API_GiveMeVectorFromMatrix( boltMatrix, ORIGIN, base );
			gi.G2API_GiveMeVectorFromMatrix( boltMatrix, NEGATIVE_X, dir );
			VectorMA( base, 512, dir, tip );
	#ifndef FINAL_BUILD
			if ( d_saberCombat->integer > 1 )
			{
				G_DebugLine(base, tip, DF3_MsToUs( 1000 ), 0x000000ff, qtrue);
			}
	#endif
			gi.trace( &trace, base, vec3_origin, vec3_origin, tip, NPC->s.number, MASK_SHOT, G2_RETURNONHIT, 10 );
			if ( trace.fraction < 1.0f )
			{//hit something
				gentity_t *traceEnt = &g_entities[trace.entityNum];

				//FIXME: too expensive!
				//if ( time == curTime )
				{//UGH
					G_PlayEffect( G_EffectIndex( "scepter/impact.efx" ), trace.endpos, trace.plane.normal );
				}

				if ( traceEnt->takedamage
					&& trace.entityNum != lastHit
					&& (!traceEnt->client || traceEnt == NPC->enemy || traceEnt->client->NPC_class != NPC->client->NPC_class) )
				{//smack
					int dmg = Q_irand( 10, 20 )*(g_spskill->integer+1);//NOTE: was 6-12
					//FIXME: debounce?
					//FIXME: do dismemberment
					G_Damage( traceEnt, NPC, NPC, vec3_origin, trace.endpos, dmg, DAMAGE_NO_KNOCKBACK, MOD_SABER );//MOD_MELEE );
					if ( traceEnt->client )
					{
						if ( !Q_irand( 0, 2 ) )
						{
							G_AddVoiceEvent( NPC, Q_irand( EV_CONFUSE1, EV_CONFUSE2 ), 10000 );
						}
						else
						{
							G_AddVoiceEvent( NPC, EV_JDETECTED3, 10000 );
						}
						G_Throw( traceEnt, dir, Q_flrand( 50, 80 ) );
						if ( traceEnt->health > 0 && !Q_irand( 0, 2 ) )//FIXME: base on skill!
						{//do pain on enemy
							G_Knockdown( traceEnt, NPC, dir, 300, qtrue );
						}
					}
					hit = qtrue;
					lastHit = trace.entityNum;
				}
			}
		}
	}
}

void Tavion_ScepterSlam( void )
{
	if ( !NPC->ghoul2.size()
		|| NPC->weaponModel[1] <= 0 )
	{
		return;
	}

	int	boltIndex = gi.G2API_AddBolt(&NPC->ghoul2[NPC->weaponModel[1]], "*weapon");
	if ( boltIndex != -1 )
	{
		mdxaBone_t	boltMatrix;
		vec3_t		handle, bottom, angles={0,NPC->currentAngles[YAW],0};
		trace_t		trace;
		gentity_t	*radiusEnts[ 128 ];
		int			numEnts;
		const float	radius = 300.0f;
		const float	halfRad = (radius/2);
		float		dist;
		int			i;
		vec3_t		mins, maxs, entDir;

		gi.G2API_GetBoltMatrix( NPC->ghoul2, NPC->weaponModel[1],
					boltIndex,
					&boltMatrix, angles, NPC->currentOrigin, (cg.time?cg.time:level.time),
					nullptr, NPC->s.modelScale );
		gi.G2API_GiveMeVectorFromMatrix( boltMatrix, ORIGIN, handle );
		VectorCopy( handle, bottom );
		bottom[2] -= 128.0f;

		gi.trace( &trace, handle, vec3_origin, vec3_origin, bottom, NPC->s.number, MASK_SHOT, G2_RETURNONHIT, 10 );
		G_PlayEffect( G_EffectIndex( "scepter/slam.efx" ), trace.endpos, trace.plane.normal );

		//Setup the bbox to search in
		for ( i = 0; i < 3; i++ )
		{
			mins[i] = trace.endpos[i] - radius;
			maxs[i] = trace.endpos[i] + radius;
		}

		//Get the number of entities in a given space
		numEnts = gi.EntitiesInBox( mins, maxs, radiusEnts, 128 );

		for ( i = 0; i < numEnts; i++ )
		{
			if ( !radiusEnts[i]->inuse )
			{
				continue;
			}

			if ( (radiusEnts[i]->flags&FL_NO_KNOCKBACK) )
			{//don't throw them back
				continue;
			}

			if ( radiusEnts[i] == NPC )
			{//Skip myself
				continue;
			}

			if ( radiusEnts[i]->client == nullptr )
			{//must be a client
				if ( G_EntIsBreakable( radiusEnts[i]->s.number, NPC ) )
				{//damage breakables within range, but not as much
					G_Damage( radiusEnts[i], NPC, NPC, vec3_origin, radiusEnts[i]->currentOrigin, 100, 0, MOD_EXPLOSIVE_SPLASH );
				}
				continue;
			}

			if ( (radiusEnts[i]->client->ps.eFlags&EF_HELD_BY_RANCOR)
				|| (radiusEnts[i]->client->ps.eFlags&EF_HELD_BY_WAMPA) )
			{//can't be one being held
				continue;
			}

			VectorSubtract( radiusEnts[i]->currentOrigin, trace.endpos, entDir );
			dist = VectorNormalize( entDir );
			if ( dist <= radius )
			{
				if ( dist < halfRad )
				{//close enough to do damage, too
					G_Damage( radiusEnts[i], NPC, NPC, vec3_origin, radiusEnts[i]->currentOrigin, Q_irand( 20, 30 ), DAMAGE_NO_KNOCKBACK, MOD_EXPLOSIVE_SPLASH );
				}
				if ( radiusEnts[i]->client
					&& radiusEnts[i]->client->NPC_class != CLASS_RANCOR
					&& radiusEnts[i]->client->NPC_class != CLASS_ATST )
				{
					float throwStr = 0.0f;
					if ( g_spskill->integer > 1 )
					{
						throwStr = 10.0f+((radius-dist)/2.0f);
						if ( throwStr > 150.0f )
						{
							throwStr = 150.0f;
						}
					}
					else
					{
						throwStr = 10.0f+((radius-dist)/4.0f);
						if ( throwStr > 85.0f )
						{
							throwStr = 85.0f;
						}
					}
					entDir[2] += 0.1f;
					VectorNormalize( entDir );
					G_Throw( radiusEnts[i], entDir, throwStr );
					if ( radiusEnts[i]->health > 0 )
					{
						if ( dist < halfRad
							|| radiusEnts[i]->client->ps.groundEntityNum != ENTITYNUM_NONE )
						{//within range of my fist or within ground-shaking range and not in the air
							G_Knockdown( radiusEnts[i], NPC, vec3_origin, 500, qtrue );
						}
					}
				}
			}
		}
	}
}

void Tavion_StartScepterBeam( void )
{
	G_PlayEffect( G_EffectIndex( "scepter/beam_warmup.efx" ), NPC->weaponModel[1], NPC->genericBolt1, NPC->s.number, NPC->currentOrigin, 0, qtrue );
	G_SoundOnEnt( NPC, CHAN_ITEM, "sound/weapons/scepter/beam_warmup.wav" );
	NPC->client->ps.legsAnimTimer = NPC->client->ps.torsoAnimTimer = 0;
	NPC_SetAnim( NPC, SETANIM_BOTH, BOTH_SCEPTER_START, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
	NPC->client->ps.torsoAnimTimer += DF3_MsToUs( 200 );
	NPC->painDebounceTime = level.time + NPC->client->ps.torsoAnimTimer;
	NPC->client->ps.pm_time = NPC->client->ps.torsoAnimTimer;
	NPC->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;
	VectorClear( NPC->client->ps.velocity );
	VectorClear( NPC->client->ps.moveDir );
}

void Tavion_StartScepterSlam( void )
{
	G_PlayEffect( G_EffectIndex( "scepter/slam_warmup.efx" ), NPC->weaponModel[1], NPC->genericBolt1, NPC->s.number, NPC->currentOrigin, 0, qtrue );
	G_SoundOnEnt( NPC, CHAN_ITEM, "sound/weapons/scepter/slam_warmup.wav" );
	NPC->client->ps.legsAnimTimer = NPC->client->ps.torsoAnimTimer = 0;
	NPC_SetAnim( NPC, SETANIM_BOTH, BOTH_TAVION_SCEPTERGROUND, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
	NPC->painDebounceTime = level.time + NPC->client->ps.torsoAnimTimer;
	NPC->client->ps.pm_time = NPC->client->ps.torsoAnimTimer;
	NPC->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;
	VectorClear( NPC->client->ps.velocity );
	VectorClear( NPC->client->ps.moveDir );
	NPC->count = 0;
}

void Tavion_SithSwordRecharge( void )
{
	if ( NPC->client->ps.torsoAnim != BOTH_TAVION_SWORDPOWER
		&& NPC->count
		&& TIMER_Done( NPC, "rechargeDebounce" )
		&& NPC->weaponModel[0] != -1 )
	{
		NPC->s.loopSound = G_SoundIndex( "sound/weapons/scepter/recharge.wav" );
		int	boltIndex = gi.G2API_AddBolt(&NPC->ghoul2[NPC->weaponModel[0]], "*weapon");
		NPC->client->ps.legsAnimTimer = NPC->client->ps.torsoAnimTimer = 0;
		NPC_SetAnim( NPC, SETANIM_BOTH, BOTH_TAVION_SWORDPOWER, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
		G_PlayEffect( G_EffectIndex( "scepter/recharge.efx" ), NPC->weaponModel[0], boltIndex, NPC->s.number, NPC->currentOrigin, NPC->client->ps.torsoAnimTimer, qtrue );
		NPC->painDebounceTime = level.time + NPC->client->ps.torsoAnimTimer;
		NPC->client->ps.pm_time = NPC->client->ps.torsoAnimTimer;
		NPC->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;
		VectorClear( NPC->client->ps.velocity );
		VectorClear( NPC->client->ps.moveDir );
		NPC->client->ps.powerups[PW_INVINCIBLE] = level.time + NPC->client->ps.torsoAnimTimer + DF3_MsToUs( 10000 );
		G_PlayEffect( G_EffectIndex( "scepter/invincibility.efx" ), NPC->playerModel, 0, NPC->s.number, NPC->currentOrigin, NPC->client->ps.torsoAnimTimer + DF3_MsToUs( 10000 ), qfalse );
		TIMER_Set( NPC, "rechargeDebounce", NPC->client->ps.torsoAnimTimer + DF3_MsToUs( 10000 + Q_irand(10000,20000) ) );
		NPC->count--;
		//now you have a chance of killing her
		NPC->flags &= ~FL_UNDYING;
	}
}

//======================================================================================
//END TAVION BOSS
//======================================================================================

void Jedi_Cloak( gentity_t *self )
{
	if ( self && self->client )
	{
		if ( !TIMER_Done( self, "nocloak" ) )
		{//DEMP2 alt-fire or script prevents recloaking
			return;
		}
		if ( !self->client->ps.powerups[PW_CLOAKED] )
		{//cloak
			self->client->ps.powerups[PW_CLOAKED] = TIME_INFINITE;
			self->client->ps.powerups[PW_UNCLOAKING] = level.time + DF3_MsToUs( 2000 );
			//FIXME: debounce attacks?
			//FIXME: temp sound
			G_SoundOnEnt( self, CHAN_ITEM, "sound/chars/shadowtrooper/cloak.wav" );
		}
	}
}

void Jedi_Decloak( gentity_t *self )
{
	if ( self && self->client )
	{
		if ( self->client->ps.powerups[PW_CLOAKED] )
		{//Uncloak
			self->client->ps.powerups[PW_CLOAKED] = 0;
			self->client->ps.powerups[PW_UNCLOAKING] = level.time + DF3_MsToUs( 2000 );
			//FIXME: temp sound
			G_SoundOnEnt( self, CHAN_ITEM, "sound/chars/shadowtrooper/decloak.wav" );
		}
	}
}

void Jedi_CheckCloak( void )
{
	if ( NPC
		&& NPC->client
		&& NPC->client->NPC_class == CLASS_SHADOWTROOPER
		&& Q_stricmpn("shadowtrooper", NPC->NPC_type, 13 ) == 0 )
	{
		if ( NPC->client->ps.SaberActive() ||
			NPC->health <= 0 ||
			NPC->client->ps.saberInFlight ||
			(NPC->client->ps.eFlags&EF_FORCE_GRIPPED) ||
			(NPC->client->ps.eFlags&EF_FORCE_DRAINED) ||
			NPC->painDebounceTime > level.time )
		{//can't be cloaked if saber is on, or dead or saber in flight or taking pain or being gripped
			Jedi_Decloak( NPC );
		}
		else if ( NPC->health > 0
			&& !NPC->client->ps.saberInFlight
			&& !(NPC->client->ps.eFlags&EF_FORCE_GRIPPED)
			&& !(NPC->client->ps.eFlags&EF_FORCE_DRAINED)
			&& NPC->painDebounceTime < level.time )
		{//still alive, have saber in hand, not taking pain and not being gripped
			Jedi_Cloak( NPC );
		}
	}
}

void Kyle_GrabEnemy( void )
{
	WP_SabersCheckLock2( NPC, NPC->enemy, (sabersLockMode_t)Q_irand(LOCK_KYLE_GRAB1,LOCK_KYLE_GRAB2) );//LOCK_KYLE_GRAB3
	TIMER_Set( NPC, "grabEnemyDebounce", NPC->client->ps.torsoAnimTimer + DF3_MsToUs( Q_irand( 4000, 20000 ) ) );
}

void Kyle_TryGrab( void )
{
	NPC_SetAnim( NPC, SETANIM_BOTH, BOTH_KYLE_GRAB, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
	NPC->client->ps.torsoAnimTimer += DF3_MsToUs( 200 );
	NPC->client->ps.weaponTime = NPC->client->ps.torsoAnimTimer;
	NPC->client->ps.saberMove = NPC->client->ps.saberMoveNext = LS_READY;
	VectorClear( NPC->client->ps.velocity );
	VectorClear( NPC->client->ps.moveDir );
	ucmd.rightmove = ucmd.forwardmove = ucmd.upmove = 0;
	NPC->painDebounceTime = level.time + NPC->client->ps.torsoAnimTimer;
	//WTF?
	NPC->client->ps.SaberDeactivate();
}

qboolean Kyle_CanDoGrab( void )
{
	if ( NPC->client->NPC_class == CLASS_KYLE && (NPC->spawnflags&1) )
	{//Boss Kyle
		if ( NPC->enemy && NPC->enemy->client )
		{//have a valid enemy
			if ( TIMER_Done( NPC, "grabEnemyDebounce" ) )
			{//okay to grab again
				if ( NPC->client->ps.groundEntityNum != ENTITYNUM_NONE
					&& NPC->enemy->client->ps.groundEntityNum != ENTITYNUM_NONE )
				{//me and enemy are on ground
					if ( !PM_InOnGroundAnim( &NPC->enemy->client->ps ) )
					{
						if ( (NPC->client->ps.weaponTime <= DF3_MsToUs( 200 )||NPC->client->ps.torsoAnim==BOTH_KYLE_GRAB)
							&& !NPC->client->ps.saberInFlight )
						{
							if ( fabs(NPC->enemy->currentOrigin[2]-NPC->currentOrigin[2])<=8.0f )
							{//close to same level of ground
								if ( DistanceSquared( NPC->enemy->currentOrigin, NPC->currentOrigin ) <= 10000.0f )
								{
									return qtrue;
								}
							}
						}
					}
				}
			}
		}
	}
	return qfalse;
}

qboolean Rosh_BeingHealed( gentity_t *self )
{
	if ( self
		&& self->NPC
		&& self->client
		&& (self->NPC->aiFlags&NPCAI_ROSH)
		&& (self->flags&FL_UNDYING)
		&& ( self->health == 1 //need healing
			|| self->client->ps.powerups[PW_INVINCIBLE] > level.time ) )//being healed
	{
		return qtrue;
	}
	return qfalse;
}

static gentity_t *Rosh_FindAliveHealer( void )
{
	for ( int i = 1; i < globals.num_entities; i++ )
	{
		gentity_t *ent = &g_entities[i];
		if ( ent->inuse && ent->NPC && (ent->NPC->aiFlags & NPCAI_HEAL_ROSH) && ent->health >= 0 )
		{
			return ent;
		}
	}
	return nullptr;
}

qboolean Rosh_TwinPresent( gentity_t *self )
{
	return Rosh_FindAliveHealer() != nullptr ? qtrue : qfalse;
}

qboolean Rosh_TwinNearBy( gentity_t *self )
{
	gentity_t *foundTwin = Rosh_FindAliveHealer();
	if ( !foundTwin )
	{//oh well, all healers are dead...
		return qfalse;
	}
	if ( self->client
		&& foundTwin->client )
	{
		if ( Distance( self->currentOrigin, foundTwin->currentOrigin ) <= 512.0f
			&& G_ClearLineOfSight( self->client->renderInfo.eyePoint, foundTwin->client->renderInfo.eyePoint, foundTwin->s.number, MASK_OPAQUE ) )
		{
			//make them look charge me for a bit while I do this
			TIMER_Set( self, "chargeMeUp", DF3_MsToUs( Q_irand( 2000, 4000 ) ) );
			return qtrue;
		}
	}
	return qfalse;
}

qboolean Kothos_HealRosh( void )
{
	if ( NPC->client
		&& NPC->client->leader
		&& NPC->client->leader->client )
	{
		if ( DistanceSquared( NPC->client->leader->currentOrigin, NPC->currentOrigin ) <= (256*256)
			&& G_ClearLineOfSight( NPC->client->leader->client->renderInfo.eyePoint, NPC->client->renderInfo.eyePoint, NPC->s.number, MASK_OPAQUE ) )
		{
			//NPC_FaceEntity( NPC->client->leader, qtrue );
			NPC_SetAnim( NPC, SETANIM_TORSO, BOTH_FORCE_2HANDEDLIGHTNING_HOLD, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
			NPC->client->ps.torsoAnimTimer = DF3_MsToUs( 1000 );

			//FIXME: unique effect and sound
			//NPC->client->ps.eFlags |= EF_POWERING_ROSH;
			if ( NPC->ghoul2.size() )
			{
				mdxaBone_t	boltMatrix;
				vec3_t		fxOrg, fxDir, angles={0,NPC->currentAngles[YAW],0};

				gi.G2API_GetBoltMatrix( NPC->ghoul2, NPC->playerModel,
							(Q_irand(0,1)?NPC->handLBolt:NPC->handRBolt),
							&boltMatrix, angles, NPC->currentOrigin, (cg.time?cg.time:level.time),
							nullptr, NPC->s.modelScale );
				gi.G2API_GiveMeVectorFromMatrix( boltMatrix, ORIGIN, fxOrg );
				VectorSubtract( NPC->client->leader->currentOrigin, fxOrg, fxDir );
				VectorNormalize( fxDir );
				G_PlayEffect( G_EffectIndex( "force/kothos_beam.efx" ), fxOrg, fxDir );
			}
			//BEG HACK LINE
			gentity_t *tent = G_TempEntity( NPC->currentOrigin, EV_KOTHOS_BEAM, qtrue );
			tent->s.otherEntityNum = NPC->s.number;
			tent->s.otherEntityNum2 = NPC->client->leader->s.number;
			//END HACK LINE

			NPC->client->leader->health += Q_irand( 1+g_spskill->integer*2, 4+g_spskill->integer*3 );//from 1-5 to 4-10
			if ( NPC->client->leader->client )
			{
				if ( NPC->client->leader->client->ps.legsAnim == BOTH_FORCEHEAL_START
					&& NPC->client->leader->health >= NPC->client->leader->max_health )
				{//let him get up now
					NPC_SetAnim( NPC->client->leader, SETANIM_BOTH, BOTH_FORCEHEAL_STOP, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
					//FIXME: temp effect
					G_PlayEffect( G_EffectIndex( "force/kothos_recharge.efx" ), NPC->client->leader->playerModel, 0, NPC->client->leader->s.number, NPC->client->leader->currentOrigin, NPC->client->leader->client->ps.torsoAnimTimer, qfalse );
					//make him invincible while we recharge him
					NPC->client->leader->client->ps.powerups[PW_INVINCIBLE] = level.time + NPC->client->leader->client->ps.torsoAnimTimer;
					NPC->client->leader->NPC->ignorePain = qfalse;
					NPC->client->leader->health = NPC->client->leader->max_health;
				}
				else
				{
					G_PlayEffect( G_EffectIndex( "force/kothos_recharge.efx" ), NPC->client->leader->playerModel, 0, NPC->client->leader->s.number, NPC->client->leader->currentOrigin, DF3_MsToUs( 500 ), qfalse );
					NPC->client->leader->client->ps.powerups[PW_INVINCIBLE] = level.time + DF3_MsToUs( 500 );
				}
			}
			//decrement
			NPC->count--;
			if ( !NPC->count )
			{
				TIMER_Set( NPC, "healRoshDebounce", DF3_MsToUs( Q_irand( 5000, 10000 ) ) );
				NPC->count = 100;
			}
			//now protect me, too
			if ( g_spskill->integer )
			{//not on easy
				G_PlayEffect( G_EffectIndex( "force/kothos_recharge.efx" ), NPC->playerModel, 0, NPC->s.number, NPC->currentOrigin, DF3_MsToUs( 500 ), qfalse );
				NPC->client->ps.powerups[PW_INVINCIBLE] = level.time + DF3_MsToUs( 500 );
			}
			return qtrue;
		}
	}
	return qfalse;
}

void Kothos_PowerRosh( void )
{
	if ( NPC->client
		&& NPC->client->leader )
	{
		if ( Distance( NPC->client->leader->currentOrigin, NPC->currentOrigin ) <= 512.0f
			&& G_ClearLineOfSight( NPC->client->leader->client->renderInfo.eyePoint, NPC->client->renderInfo.eyePoint, NPC->s.number, MASK_OPAQUE ) )
		{
			NPC_FaceEntity( NPC->client->leader, qtrue );
			NPC_SetAnim( NPC, SETANIM_TORSO, BOTH_FORCELIGHTNING_HOLD, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
			NPC->client->ps.torsoAnimTimer = DF3_MsToUs( 500 );
			//FIXME: unique effect and sound
			//NPC->client->ps.eFlags |= EF_POWERING_ROSH;
			G_PlayEffect( G_EffectIndex( "force/kothos_beam.efx" ), NPC->playerModel, NPC->handLBolt, NPC->s.number, NPC->currentOrigin, DF3_MsToUs( 500 ), qfalse );
			if ( NPC->client->leader->client )
			{//hmm, give him some force?
				NPC->client->leader->client->ps.forcePower++;
			}
		}
	}
}

qboolean Kothos_Retreat( void )
{
	Game_NavSteerEvadeWithLeader( NPC, NPC->enemy, NPC->client->leader, &ucmd );
	if ( (NPCInfo->aiFlags&NPCAI_BLOCKED) )
	{
		if ( level.time - NPCInfo->blockedDebounceTime > DF3_MsToUs( 1000 ) )
		{
			return qfalse;
		}
	}
	return qtrue;
}

#define TWINS_DANGER_DIST_EASY (128.0f*128.0f)
#define TWINS_DANGER_DIST_MEDIUM (192.0f*192.0f)
#define TWINS_DANGER_DIST_HARD (256.0f*256.0f)
float Twins_DangerDist( void )
{
	switch ( g_spskill->integer )
	{
	case 0:
		return TWINS_DANGER_DIST_EASY;
		break;
	case 1:
		return TWINS_DANGER_DIST_MEDIUM;
		break;
	case 2:
	default:
		return TWINS_DANGER_DIST_HARD;
		break;
	}
}

qboolean Jedi_InSpecialMove( void )
{
	if ( NPC->client->ps.torsoAnim == BOTH_KYLE_PA_1
		|| NPC->client->ps.torsoAnim == BOTH_KYLE_PA_2
		|| NPC->client->ps.torsoAnim == BOTH_KYLE_PA_3
		|| NPC->client->ps.torsoAnim == BOTH_PLAYER_PA_1
		|| NPC->client->ps.torsoAnim == BOTH_PLAYER_PA_2
		|| NPC->client->ps.torsoAnim == BOTH_PLAYER_PA_3
		|| NPC->client->ps.torsoAnim == BOTH_FORCE_DRAIN_GRAB_END
		|| NPC->client->ps.torsoAnim == BOTH_FORCE_DRAIN_GRABBED )
	{
		NPC_UpdateAngles( qtrue, qtrue );
		return qtrue;
	}

	if ( Jedi_InNoAIAnim( NPC ) )
	{//in special anims, don't do force powers or attacks, just face the enemy
		if ( NPC->enemy )
		{
			NPC_FaceEnemy( qtrue );
		}
		else
		{
			NPC_UpdateAngles( qtrue, qtrue );
		}
		return qtrue;
	}

	/*
	if ( NPC->client->ps.forceGripEntityNum < ENTITYNUM_WORLD
		&& (NPC->client->ps.forcePowersActive&(1<<FP_GRIP))
		&& NPC->client->ps.forcePowerLevel[FP_GRIP] > FORCE_LEVEL_2 )
	{//stop facing the enemy, just use your current angles
		NPC_UpdateAngles( qtrue, qtrue );
	}
	*/

	if ( NPC->client->ps.torsoAnim == BOTH_FORCE_DRAIN_GRAB_START
		|| NPC->client->ps.torsoAnim == BOTH_FORCE_DRAIN_GRAB_HOLD )
	{
		if ( !TIMER_Done( NPC, "draining" ) )
		{//FIXME: what do we do if we ran out of power?  NPC's can't?
			//FIXME: don't keep turning to face enemy or we'll end up spinning around
			ucmd.buttons |= BUTTON_FORCE_DRAIN;
		}
		NPC_UpdateAngles( qtrue, qtrue );
		return qtrue;
	}

	if ( NPC->client->ps.torsoAnim == BOTH_TAVION_SWORDPOWER )
	{
		NPC->health += Q_irand( 1, 2 );
		if ( NPC->health > NPC->max_health )
		{
			NPC->health = NPC->max_health;
		}
		NPC_UpdateAngles( qtrue, qtrue );
		return qtrue;
	}

	if ( NPC->client->ps.torsoAnim == BOTH_SCEPTER_START )
	{
		if ( NPC->client->ps.torsoAnimTimer <= DF3_MsToUs( 100 ) )
		{//go into the hold
			NPC->s.loopSound = G_SoundIndex( "sound/weapons/scepter/loop.wav" );
			G_PlayEffect( G_EffectIndex( "scepter/beam.efx" ), NPC->weaponModel[1], NPC->genericBolt1, NPC->s.number, NPC->currentOrigin, DF3_MsToUs( 10000 ), qtrue );
			NPC->client->ps.legsAnimTimer = NPC->client->ps.torsoAnimTimer = 0;
			NPC_SetAnim( NPC, SETANIM_BOTH, BOTH_SCEPTER_HOLD, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
			NPC->client->ps.torsoAnimTimer += DF3_MsToUs( 200 );
			NPC->painDebounceTime = level.time + NPC->client->ps.torsoAnimTimer;
			NPC->client->ps.pm_time = NPC->client->ps.torsoAnimTimer;
			NPC->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;
			VectorClear( NPC->client->ps.velocity );
			VectorClear( NPC->client->ps.moveDir );
		}
		if ( NPC->enemy )
		{
			NPC_FaceEnemy( qtrue );
		}
		else
		{
			NPC_UpdateAngles( qtrue, qtrue );
		}
		return qtrue;
	}
	else if ( NPC->client->ps.torsoAnim == BOTH_SCEPTER_HOLD )
	{
		if ( NPC->client->ps.torsoAnimTimer <= DF3_MsToUs( 100 ) )
		{
			NPC->s.loopSound = 0;
			G_StopEffect( G_EffectIndex( "scepter/beam.efx" ), NPC->weaponModel[1], NPC->genericBolt1, NPC->s.number );
			NPC->client->ps.legsAnimTimer = NPC->client->ps.torsoAnimTimer = 0;
			NPC_SetAnim( NPC, SETANIM_BOTH, BOTH_SCEPTER_STOP, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
			NPC->painDebounceTime = level.time + NPC->client->ps.torsoAnimTimer;
			NPC->client->ps.pm_time = NPC->client->ps.torsoAnimTimer;
			NPC->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;
			VectorClear( NPC->client->ps.velocity );
			VectorClear( NPC->client->ps.moveDir );
		}
		else
		{
			Tavion_ScepterDamage();
		}
		if ( NPC->enemy )
		{
			NPC_FaceEnemy( qtrue );
		}
		else
		{
			NPC_UpdateAngles( qtrue, qtrue );
		}
		return qtrue;
	}
	else if ( NPC->client->ps.torsoAnim == BOTH_SCEPTER_STOP )
	{
		if ( NPC->enemy )
		{
			NPC_FaceEnemy( qtrue );
		}
		else
		{
			NPC_UpdateAngles( qtrue, qtrue );
		}
		return qtrue;
	}
	else if ( NPC->client->ps.torsoAnim == BOTH_TAVION_SCEPTERGROUND )
	{
		if ( NPC->client->ps.torsoAnimTimer <= DF3_MsToUs( 1200 )
			&& !NPC->count )
		{
			Tavion_ScepterSlam();
			NPC->count = 1;
		}
		NPC_UpdateAngles( qtrue, qtrue );
		return qtrue;
	}

	if ( Jedi_CultistDestroyer( NPC ) )
	{
		if ( !NPC->takedamage )
		{//ready to explode
			if ( NPC->useDebounceTime <= level.time )
			{
				//this should damage everyone - FIXME: except other destroyers?
				NPC->client->playerTeam = TEAM_FREE;//FIXME: will this destroy wampas, tusken & rancors?
				WP_Explode( NPC );
				return qtrue;
			}
			if ( NPC->enemy )
			{
				NPC_FaceEnemy( qfalse );
			}
			return qtrue;
		}
	}

	if ( NPC->client->NPC_class == CLASS_REBORN )
	{
		if ( (NPCInfo->aiFlags&NPCAI_HEAL_ROSH) )
		{
			if ( !NPC->client->leader )
			{//find Rosh
				NPC->client->leader = G_Find( nullptr, FOFS(NPC_type), "rosh_dark" );
			}
			//NPC->client->ps.eFlags &= ~EF_POWERING_ROSH;
			if ( NPC->client->leader )
			{
				qboolean helpingRosh = qfalse;
				NPC->flags |= FL_LOCK_PLAYER_WEAPONS;
				NPC->client->leader->flags |= FL_UNDYING;
				if ( NPC->client->leader->client )
				{
					NPC->client->leader->client->ps.forcePowersKnown |= FORCE_POWERS_ROSH_FROM_TWINS;
					if ( NPC->client->leader->client->ps.legsAnim == BOTH_FORCEHEAL_START
						&& TIMER_Done( NPC, "healRoshDebounce" ) )
					{
						if ( Kothos_HealRosh() )
						{
							helpingRosh = qtrue;
						}
						else
						{//can't get to him!
							NPC_BSJedi_FollowLeader();
							NPC_UpdateAngles( qtrue, qtrue );
							return qtrue;
						}
					}
				}

				/*
				if ( !helpingRosh
					&& !TIMER_Done( NPC->client->leader, "chargeMeUp" )
					&& NPC->client->leader->health > 0)
				{
					Kothos_PowerRosh();
					helpingRosh = qtrue;
				}
				*/

				if ( helpingRosh )
				{
					WP_ForcePowerStop( NPC, FP_LIGHTNING );
					WP_ForcePowerStop( NPC, FP_DRAIN );
					WP_ForcePowerStop( NPC, FP_GRIP );
					NPC_FaceEntity( NPC->client->leader, qtrue );
					return qtrue;
				}
				else if ( NPC->enemy && DistanceSquared( NPC->enemy->currentOrigin, NPC->currentOrigin ) < Twins_DangerDist() )
				{
					if ( NPC->enemy && Kothos_Retreat() )
					{
						NPC_FaceEnemy( qtrue );
						//NPC_UpdateAngles( qtrue, qtrue );
						if ( TIMER_Done( NPC, "attackDelay" ) )
						{
							if ( NPC->painDebounceTime > level.time
								|| (NPC->health < 100 && Q_irand(-20, (g_spskill->integer+1)*10) > 0 )
								|| !Q_irand( 0, 80-(g_spskill->integer*20) ) )
							{
								NPC->flags &= ~FL_LOCK_PLAYER_WEAPONS;
								switch ( Q_irand( 0, 7+g_spskill->integer ) )//on easy: no lightning
								{
								case 0:
								case 1:
								case 2:
								case 3:
									ForceThrow( NPC, qfalse, qfalse );
									NPC->client->ps.weaponTime = DF3_MsToUs( Q_irand( 1000, 3000 ) + (2-g_spskill->integer)*1000 );
									if ( NPC->painDebounceTime <= level.time
										&& NPC->health >= 100 )
									{
										TIMER_Set( NPC, "attackDelay", NPC->client->ps.weaponTime );
									}
									break;
								case 4:
								case 5:
									ForceDrain2( NPC );
									NPC->client->ps.weaponTime = DF3_MsToUs( Q_irand( 3000, 6000 ) + (2-g_spskill->integer)*2000 );
									TIMER_Set( NPC, "draining", NPC->client->ps.weaponTime );
									if ( NPC->painDebounceTime <= level.time
										&& NPC->health >= 100 )
									{
										TIMER_Set( NPC, "attackDelay", NPC->client->ps.weaponTime );
									}
									break;
								case 6:
								case 7:
									if ( NPC->enemy && InFOV( NPC->enemy->currentOrigin, NPC->currentOrigin, NPC->client->ps.viewangles, 20, 30 ) )
									{
										NPC->client->ps.weaponTime = DF3_MsToUs( Q_irand( 3000, 6000 ) + (2-g_spskill->integer)*2000 );
										TIMER_Set( NPC, "gripping", DF3_MsToUs( 3000 ) );
										if ( NPC->painDebounceTime <= level.time
											&& NPC->health >= 100 )
										{
											TIMER_Set( NPC, "attackDelay", NPC->client->ps.weaponTime );
										}
									}
									break;
								case 8:
								case 9:
								default:
									ForceLightning( NPC );
									if ( NPC->client->ps.forcePowerLevel[FP_LIGHTNING] > FORCE_LEVEL_1 )
									{
										NPC->client->ps.weaponTime = DF3_MsToUs( Q_irand( 3000, 6000 ) + (2-g_spskill->integer)*2000 );
										TIMER_Set( NPC, "holdLightning", NPC->client->ps.weaponTime );
									}
									if ( NPC->painDebounceTime <= level.time
										&& NPC->health >= 100 )
									{
										TIMER_Set( NPC, "attackDelay", NPC->client->ps.weaponTime );
									}
									break;
								}
							}
						}
						else
						{
							NPC->flags &= ~FL_LOCK_PLAYER_WEAPONS;
						}
						Jedi_TimersApply();
						return qtrue;
					}
					else
					{
						NPC->flags &= ~FL_LOCK_PLAYER_WEAPONS;
					}
				}
				else if ( !G_ClearLOS( NPC, NPC->client->leader )
					|| DistanceSquared( NPC->currentOrigin, NPC->client->leader->currentOrigin ) > (512*512) )
				{//can't see Rosh or too far away, catch up with him
					if ( !TIMER_Done( NPC, "attackDelay" ) )
					{
						NPC->flags &= ~FL_LOCK_PLAYER_WEAPONS;
					}
					NPC_BSJedi_FollowLeader();
					NPC_UpdateAngles( qtrue, qtrue );
					return qtrue;
				}
				else
				{
					if ( !TIMER_Done( NPC, "attackDelay" ) )
					{
						NPC->flags &= ~FL_LOCK_PLAYER_WEAPONS;
					}
					Game_NavSteerStop( NPC, &ucmd );
					NPC_FaceEnemy( qtrue );
					//NPC_UpdateAngles( qtrue, qtrue );
					return qtrue;
					//NPC_BSJedi_FollowLeader();
				}
			}
			NPC_UpdateAngles( qtrue, qtrue );
			//NPC->client->ps.eFlags &= ~EF_POWERING_ROSH;
			//G_StopEffect( G_EffectIndex( "force/kothos_beam.efx" ), NPC->playerModel, NPC->handLBolt, NPC->s.number );
		}
		else if ( (NPCInfo->aiFlags&NPCAI_ROSH) )
		{
			if ( (NPC->flags&FL_UNDYING) )
			{//Vil and/or Dasariah still around to heal me
				if ( NPC->health == 1 //need healing
					|| NPC->client->ps.powerups[PW_INVINCIBLE] > level.time )//being healed
				{//FIXME: custom anims
					if ( Rosh_TwinPresent( NPC ) )
					{
						if ( !NPC->client->ps.weaponTime )
						{//not attacking
							if ( NPC->client->ps.legsAnim != BOTH_FORCEHEAL_START
								&& NPC->client->ps.legsAnim != BOTH_FORCEHEAL_STOP )
							{//get down and wait for Vil or Dasariah to help us
								//FIXME: sound?
								NPC->client->ps.legsAnimTimer = NPC->client->ps.torsoAnimTimer = 0;
								NPC_SetAnim( NPC, SETANIM_BOTH, BOTH_FORCEHEAL_START, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
								NPC->client->ps.torsoAnimTimer = NPC->client->ps.legsAnimTimer = DF3_MsToUs( -1 );
								NPC->client->ps.SaberDeactivate();
								NPCInfo->ignorePain = qtrue;
							}
						}
						NPC->client->ps.saberBlocked = BLOCKED_NONE;
						NPC->client->ps.saberMove = NPC->client->ps.saberMoveNext = LS_NONE;
						NPC->painDebounceTime = level.time + DF3_MsToUs( 500 );
						NPC->client->ps.pm_time = DF3_MsToUs( 500 );
						NPC->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;
						VectorClear( NPC->client->ps.velocity );
						VectorClear( NPC->client->ps.moveDir );
						return qtrue;
					}
				}
			}
		}
	}

	if ( PM_SuperBreakWinAnim( NPC->client->ps.torsoAnim ) )
	{
		NPC_FaceEnemy( qtrue );
		if ( NPC->client->ps.groundEntityNum != ENTITYNUM_NONE )
		{
			VectorClear( NPC->client->ps.velocity );
		}
		VectorClear( NPC->client->ps.moveDir );
		ucmd.rightmove = ucmd.forwardmove = ucmd.upmove = 0;
		return qtrue;
	}

	return qfalse;
}

