// GAME-11: Decomposed from trigger.cpp
#include "_pch_cpp.h"
#include "entity.h"
#include "trigger.h"
#include "scriptmaster.h"
#include "worldspawn.h"
#include "misc.h"
#include "specialfx.h"
#include "sentient.h"
#include "item.h"
#include "player.h"
#include "camera.h"
#include "actor.h"
#include "sim_utils.h"
#include "weaputils.h"
#include "gameplaymanager.h"
#include "spawners.h"

#define VISIBLE             1
#define TRIGGER_PLAYERS     4
#define TRIGGER_MONSTERS    8
#define TRIGGER_PROJECTILES 16
#define TRIGGER_SCRIPTSLAVE 32

CLASS_DECLARATION( Trigger, TriggerPush, "trigger_push" )
{
	{ &EV_Trigger_Effect,				&TriggerPush::Push },
	{ &EV_SetAngle,						&TriggerPush::SetPushDir },
	{ &EV_TriggerPush_SetPushSpeed,		&TriggerPush::SetPushSpeed },

	{ NULL, NULL }
};

void TriggerPush::Push( Event *ev )
{
	Entity *other;
	
	other = ev->GetEntity( 1 );
	if ( other )
	{
		const char * targ;
		Entity *ent;
		
		targ = Target ();
		if ( targ[ 0 ] )
		{
			ent = G_FindTarget( NULL, Target() );
			if ( ent )
            {
				other->velocity = G_CalculateImpulse
					(
					other->origin,
					ent->origin,
					speed,
					other->gravity
					);
            }
		}
		else
		{
			float dot;
			
			// find out how much velocity we have in this direction
			dot = triggerDir * other->velocity;
			// subtract it out and add in our velocity
			other->velocity += ( speed - dot ) * triggerDir;
		}
		
		other->VelocityModified();
		movetype = MOVETYPE_TOSS; // Set movetype so actors can get pushed.
	}
}

void TriggerPush::SetPushDir( Event *ev )
{
	float angle;
	
	angle = ev->GetFloat( 1 );
	// this is used, since we won't need elsewhere
	triggerDir = G_GetMovedir( angle );
}

void TriggerPush::SetPushSpeed( Event *ev )
{
	speed = ev->GetFloat( 1 );
}

TriggerPush::TriggerPush()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	speed = 1000;
	respondto = spawnflags ^ ( TRIGGER_PLAYERS | TRIGGER_MONSTERS | TRIGGER_PROJECTILES );
}

/*****************************************************************************/
/*QUAKED trigger_pushany (1 0 0) ? x x NOT_PLAYERS NOT_MONSTERS NOT_PROJECTILES

Pushes entities as if they were caught in a heavy wind.

"speed" indicates the rate that entities are pushed (default 1000).
"angles" indicates the direction of the push
"key" The item needed to activate this. (default nothing)
"target" if target is set, then a velocity will be calculated based on speed

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not push players
If NOT_MONSTERS is set, the trigger will not push monsters
If NOT_PROJECTILES is set, the trigger will not push projectiles (rockets, grenades, etc.)

******************************************************************************/

Event EV_TriggerPushAny_SetSpeed
(
	"speed",
	EV_DEFAULT,
	"f",
	"speed",
	"Set the speed."
);

CLASS_DECLARATION( Trigger, TriggerPushAny, "trigger_pushany" )
{
	{ &EV_TriggerPushAny_SetSpeed,		&TriggerPushAny::SetSpeed },
	{ &EV_Trigger_Effect,				&TriggerPushAny::Push },

	{ NULL, NULL }
};

TriggerPushAny::TriggerPushAny()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	speed = 1000;
	respondto = spawnflags ^ ( TRIGGER_PLAYERS | TRIGGER_MONSTERS | TRIGGER_PROJECTILES );
}

void TriggerPushAny::Push( Event *ev )
{
	Entity *other;
	
	other = ev->GetEntity( 1 );
	if ( other )
	{
		Entity *ent;
		
		if ( target.length() )
		{
			ent = G_FindTarget( NULL, target.c_str() );
			if ( ent )
            {
				other->velocity = G_CalculateImpulse
					(
					other->origin,
					ent->origin,
					speed,
					other->gravity
					);
            }
		}
		else
		{
			other->velocity = Vector( orientation[ 0 ] ) * speed;
		}
		other->VelocityModified();
	}
}

void TriggerPushAny::SetSpeed( Event *ev )
{
	speed = ev->GetFloat( 1 );
}

//================================================================================================
//
// TriggerSound stuff
//
//================================================================================================

Event EV_TriggerPlaySound_SetVolume
(
	"volume",
	EV_DEFAULT,
	"f",
	"volume",
	"Sets the volume."
);
Event EV_TriggerPlaySound_SetMinDist
(
	"min_dist",
	EV_DEFAULT,
	"f",
	"min_dist",
	"Sets the minimum distance."
);
Event EV_TriggerPlaySound_SetChannel
(
	"channel",
	EV_DEFAULT,
	"i",
	"channel",
	"Sets the sound channel to play on."
);

CLASS_DECLARATION( Trigger, TriggerPlaySound, "play_sound_triggered" )
{
	{ &EV_Trigger_Effect,						&TriggerPlaySound::ToggleSound },
	{ &EV_TriggerPlaySound_SetVolume,			&TriggerPlaySound::SetVolume },
	{ &EV_TriggerPlaySound_SetMinDist,			&TriggerPlaySound::SetMinDist },
	{ &EV_TriggerPlaySound_SetChannel,			&TriggerPlaySound::SetChannel },
	{ &EV_Touch,								NULL },

	{ NULL, NULL }
};

void TriggerPlaySound::ToggleSound( Event * )
{
	if ( !state )
	{
		// noise should already be initialized
		if ( Noise().length() )
		{
			if ( ambient || ( spawnflags & TOGGLESOUND ) )
            {
				state = 1;
            }
			
			if ( ambient )
            {
				LoopSound( Noise().c_str(), volume, min_dist );
            }
			else
            {
				Sound( Noise(), channel, volume, min_dist );
            }
		}
	}
	else
	{
		state = 0;
		if ( ambient )
		{
			StopLoopSound();
		}
		else
		{
			StopSound( channel );
		}
	}
}

void TriggerPlaySound::StartSound( void )
{
	// turn the current one off
	state = 1;
	ToggleSound( NULL );
	
	// start it up again
	state = 0;
	ToggleSound( NULL );
}

void TriggerPlaySound::SetVolume( float vol )
{
	volume = vol;
}

void TriggerPlaySound::SetVolume( Event *ev )
{
	volume = ev->GetFloat( 1 );
}

void TriggerPlaySound::SetMinDist( float dist )
{
	min_dist = dist;
}

void TriggerPlaySound::SetMinDist( Event *ev )
{
	min_dist = ev->GetFloat( 1 );
}

void TriggerPlaySound::SetChannel( Event *ev )
{
	channel = ev->GetInteger( 1 );
}

TriggerPlaySound::TriggerPlaySound()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	//
	// this is here so that it gets sent over at least once
	//
	PostEvent( EV_Show, EV_POSTSPAWN );
	
	ambient     = false;
	volume		= DEFAULT_VOL;
	channel		= CHAN_VOICE;
	state			= 0;
	respondto	= spawnflags ^ TRIGGER_PLAYERS;
	min_dist		= DEFAULT_MIN_DIST;
	
	if ( spawnflags & ( AMBIENT_ON | AMBIENT_OFF ) )
	{
		ambient = true;
		if ( spawnflags & AMBIENT_ON )
		{
			PostEvent( EV_Trigger_Effect, EV_POSTSPAWN );
		}
	}
}

/*****************************************************************************/
/*QUAKED sound_speaker (0 0.75 0.75) (-8 -8 -8) (8 8 8) AMBIENT-ON AMBIENT-OFF NOT_PLAYERS MONSTERS PROJECTILES TOGGLE

play a sound when it is used

AMBIENT-ON specifies an ambient sound that starts on
AMBIENT-OFF specifies an ambient sound that starts off
TOGGLE specifies that the speaker toggles on triggering

if (AMBIENT-?) is not set, then the sound is sent over explicitly this creates more net traffic

"volume" how loud 0-4 (1 default full volume, ambients do not respond to volume)
"noise" sound to play
"channel" channel on which to play sound\
(0 auto, 1 weapon, 2 voice, 3 item, 4 body, 8 don't use PHS) (voice is default)
"key" The item needed to activate this. (default nothing)
"thread" name of thread to trigger.  This can be in a different script file as well\
by using the '::' notation.

Normal sounds play each time the target is used.

Ambient Looped sounds have a volume 1, and the use function toggles it on/off.

If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)

******************************************************************************/

CLASS_DECLARATION( TriggerPlaySound, TriggerSpeaker, "sound_speaker" )
{
	{ &EV_Touch,	NULL },
	{ NULL, NULL }
};

TriggerSpeaker::TriggerSpeaker()
{
}

/*****************************************************************************/
/*QUAKED trigger_changelevel (1 0 0) ? NO_INTERMISSION x NOT_PLAYERS MONSTERS PROJECTILES

When the player touches this, he gets sent to the map listed in the "map" variable.
Unless the NO_INTERMISSION flag is set, the view will go to the info_intermission
spot and display stats.

"spawnspot"  name of the spawn location to start at in next map.
"key"          The item needed to activate this. (default nothing)
"thread" This defaults to "LevelComplete" and should point to a thread that is called just
before the level ends.

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)

******************************************************************************/

Event EV_TriggerChangeLevel_Map
(
	"map",
	EV_SCRIPTONLY,
	"s",
	"map_name",
	"Sets the map to change to when triggered."
);
Event EV_TriggerChangeLevel_SpawnSpot
(
	"spawnspot",
	EV_SCRIPTONLY,
	"s",
	"spawn_spot",
	"Sets the spawn spot to use."
);

CLASS_DECLARATION( Trigger, TriggerChangeLevel, "trigger_changelevel" )
{
	{ &EV_Trigger_Effect,					&TriggerChangeLevel::ChangeLevel },
	{ &EV_TriggerChangeLevel_Map,			&TriggerChangeLevel::SetMap },
	{ &EV_TriggerChangeLevel_SpawnSpot,		&TriggerChangeLevel::SetSpawnSpot },
	{ &EV_Trigger_SetThread,				&TriggerChangeLevel::SetThread },

	{ NULL, NULL }
};

TriggerChangeLevel::TriggerChangeLevel()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	// default level change thread
	changethread = "LevelComplete";
	respondto = spawnflags ^ TRIGGER_PLAYERS;
}

void TriggerChangeLevel::SetMap( Event *ev )
{
	map = ev->GetString( 1 );
}

void TriggerChangeLevel::SetSpawnSpot( Event *ev )
{
	spawnspot = ev->GetString( 1 );
}

void TriggerChangeLevel::SetThread( Event *ev )
{
	// We have to handle calling the thread ourselves, so clear out Trigger's thread variable
	thread = "";
	changethread = ev->GetString( 1 );
}

void TriggerChangeLevel::ChangeLevel( Event *ev )
{
	Entity *other;
	
	other = ev->GetEntity( 1 );
	
	if ( level.intermissiontime )
	{
		// already activated
		return;
	}
	
	// if noexit, do a ton of damage to other (removed: SP only)
	
	// GEO-02: Seamless in-world transition when destination part lives inside the current stitched world.
	if ( map.length() )
	{
		str clean = map;
		clean.tolower();
		const char *raw = clean.c_str();
		if ( !Q_stricmpn( raw, "maps/", 5 ) ) raw += 5;
		else if ( !Q_stricmpn( raw, "level/", 6 ) ) raw += 6;
		char mapId[MAX_QPATH];
		size_t outLen = 0;
		for ( size_t i = 0; raw[i] && raw[i] != '$' && outLen + 1 < sizeof( mapId ); ++i )
		{
			char ch = raw[i];
			if ( ch == '/' || ch == '\\' || ch == '-' || ch == ' ' )
				ch = '_';
			mapId[outLen++] = ch;
		}
		mapId[outLen] = '\0';
		if ( outLen > 4 && ( !Q_stricmp( mapId + outLen - 4, ".bsp" ) || !Q_stricmp( mapId + outLen - 4, ".dfw" ) ) )
			mapId[outLen - 4] = '\0';

		char destName[MAX_QPATH + 16];
		Com_sprintf( destName, sizeof( destName ), "stitch_map_%s", mapId );
		Entity *dest = G_FindTarget( NULL, destName );
		if ( dest )
		{
			Entity *traveler = ( other && other->isSubclassOf( Player ) ) ? other : g_entities[0].entity;
			if ( traveler && traveler->isSubclassOf( Player ) )
			{
				const int targetSec = gi.GetStitchSectionForPoint
					? gi.GetStitchSectionForPoint( dest->origin ) : -1;
				Entity *arrival = dest;
				if ( spawnspot.length() )
				{
					Entity *spotEnt = nullptr;
					if ( targetSec > 0 )
					{
						char prefSpot[MAX_QPATH + 16];
						Com_sprintf( prefSpot, sizeof( prefSpot ), "s%d_%s", targetSec, spawnspot.c_str() );
						spotEnt = G_FindTarget( NULL, prefSpot );
					}
					if ( !spotEnt )
						spotEnt = G_FindTarget( NULL, spawnspot.c_str() );
					if ( spotEnt )
						arrival = spotEnt;
				}
				Player *pl = static_cast<Player *>( traveler );
				pl->setOrigin( arrival->origin );
				pl->setAngles( arrival->angles );
				pl->NoLerpThisFrame();
				if ( pl->client )
				{
					pl->client->ps.pm_flags |= PMF_TIME_TELEPORT;
					for ( int i = 0; i < 3; ++i )
						pl->client->ps.delta_angles[i] = ANGLE2SHORT( arrival->angles[i] - pl->client->cmd_angles[i] );
					VectorCopy( arrival->angles, pl->client->ps.viewangles );
				}
				pl->CameraCut();
				// FIX-05: Exit any lingering cutscene camera/letterbox/fadeout when a
				// cutscene section transitions seamlessly into a playable stitched section.
				const bool hadFadeOut = ( level.m_fade_type == fadeout && level.m_fade_alpha > 0.05f );
				const bool hadCam = level.cinematic || ( pl->client && ( pl->client->ps.pm_flags & PMF_CAMERA_VIEW ) );
				if ( hadCam || level.m_letterbox_fraction > 0.0f )
				{
					SetCamera( NULL, 0.0f );
					G_StopCinematic();
					level.playerfrozen = false;
					if ( pl->client )
						pl->client->ps.pm_flags &= ~PMF_CAMERA_VIEW;
					level.m_letterbox_time = 0.0f;
					level.m_letterbox_time_start = 0.0f;
					level.m_letterbox_fraction = 0.0f;
					level.m_letterbox_dir = letterbox_out;
				}
				if ( hadFadeOut )
				{
					level.m_fade_type = fadein;
					level.m_fade_time_start = 0.5f;
					level.m_fade_time = 0.5f;
					level.m_fade_alpha = 1.0f;
				}
				gi.cvar_set( "bosshealth", "0" );
				gi.cvar_set( "bossname", "" );
				if ( targetSec >= 0 )
				{
					level.SetActiveStitchSection( targetSec );
				}
				char enterThread[MAX_QPATH + 16];
				Com_sprintf( enterThread, sizeof( enterThread ), "stitch_enter_%s", mapId );
				ExecuteThread( enterThread, true, this );
				return;
			}
		}
	}

	// tell the script that the player's not ready so that if we return to this map,
	// we can do something about it.
	Director.PlayerNotReady();
	
	//
	// make sure we execute the thread before changing
	//
	if ( changethread.length() )
	{
		ExecuteThread( changethread , true , this );
	}
	
	if ( spawnspot.length() )
	{
		G_BeginIntermission( ( map + "$" + spawnspot ).c_str() );
	}
	else
	{
		G_BeginIntermission( map.c_str() );
	}
}

const char *TriggerChangeLevel::Map( void )
{
	return map.c_str();
}

const char *TriggerChangeLevel::SpawnSpot( void )
{
	return spawnspot.c_str();
}

/*****************************************************************************/
/*QUAKED trigger_use (1 0 0) ? VISIBLE x NOT_PLAYERS MONSTERS

Activates targets when 'used' by an entity
"key"          The item needed to activate this. (default nothing)
"thread" name of thread to trigger.  This can be in a different script file as well\
by using the '::' notation.

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters

******************************************************************************/

CLASS_DECLARATION( Trigger, TriggerUse, "trigger_use" )
{
	{ &EV_Use,						&TriggerUse::TriggerStuff },
	{ &EV_Touch,					NULL },

	{ NULL, NULL }
};

TriggerUse::TriggerUse()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	if ( spawnflags & VISIBLE )
	{
		showModel();
		setMoveType( MOVETYPE_PUSH );
		setSolidType( SOLID_BSP );
	}
	
	respondto = ( spawnflags ^ TRIGGER_PLAYERS ) & ~TRIGGER_PROJECTILES;
}

/*****************************************************************************/
/*QUAKED trigger_useonce (1 0 0) ? VISIBLE x NOT_PLAYERS MONSTERS

Activates targets when 'used' by an entity, but only once
"key"          The item needed to activate this. (default nothing)
"thread" name of thread to trigger.  This can be in a different script file as well\
by using the '::' notation.

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters

******************************************************************************/

CLASS_DECLARATION( TriggerUse, TriggerUseOnce, "trigger_useonce" )
{
	{ &EV_Touch,				NULL },

	{ NULL, NULL }
};

TriggerUseOnce::TriggerUseOnce()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	// Only allow 1 use.
	count = 1;
	
	respondto = ( spawnflags ^ TRIGGER_PLAYERS ) & ~TRIGGER_PROJECTILES;
}

/*****************************************************************************/
/*QUAKED trigger_hurt (1 0 0) ? x x NOT_PLAYERS NOT_MONSTERS PROJECTILES

"damage" amount of damage to cause. (default 10)
"key"          The item needed to activate this. (default nothing)
"damagetype" what kind of damage should be given to the player. (default CRUSH)

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not hurt players
If NOT_MONSTERS is set, the trigger does not hurt monsters
If PROJECTILES is set, the trigger will hurt projectiles (rockets, grenades, etc.)

******************************************************************************/

Event EV_TriggerHurt_SetDamage
(
	"damage",
	EV_SCRIPTONLY,
	"f",
	"damage",
	"Sets the amount of damage to do."
);
Event EV_TriggerHurt_SetDamageType
(
	"damagetype",
	EV_SCRIPTONLY,
	"s",
	"damageType",
	"Sets the type of damage a TriggerHurt delivers."
);

CLASS_DECLARATION( TriggerUse, TriggerHurt, "trigger_hurt" )
{
	{ &EV_Trigger_Effect,						&TriggerHurt::Hurt },
	{ &EV_TriggerHurt_SetDamage,				&TriggerHurt::SetDamage },
	{ &EV_SetGameplayDamage,					&TriggerHurt::setDamage },
	{ &EV_TriggerHurt_SetDamageType,			&TriggerHurt::DamageType },
	{ &EV_Touch,								&Trigger::TriggerStuff },

	{ NULL, NULL }
};

TriggerHurt::TriggerHurt()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	damage = 10;
	damage_type = MOD_CRUSH;
	respondto = spawnflags ^ ( TRIGGER_PLAYERS | TRIGGER_MONSTERS );
}

//--------------------------------------------------------------
//
// Name:			setDamage
// Class:			TriggerHurt
//
// Description:		This function acts as a filter to the real function.
//					It gets data from the database, and then passes it
//					along to the original event.  This is here as an attempt
//					to sway people into using the database standard instead of
//					hardcoded numbers.
//
// Parameters:		Event *ev
//						str -- The value keyword from the database (low, medium, high, etc).
//
// Returns:			None
//
//--------------------------------------------------------------
void TriggerHurt::setDamage( Event *ev )
{
	if ( ev->NumArgs() < 1 )
		return;

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();	
	if ( !gpm->hasFormula("OffensiveDamage") )
		return;

	str damagestr = ev->GetString( 1 );
	float damagemod = 1.0f;
	if ( gpm->getDefine(damagestr) != "" )
		damagemod = Q_atof(gpm->getDefine(damagestr));
	GameplayFormulaData fd(this, 0, 0, "");
	float finaldamage = gpm->calculate("OffensiveDamage", fd, damagemod);
	Event *newev = new Event(EV_TriggerHurt_SetDamage);
	newev->AddFloat(finaldamage);
	ProcessEvent(newev);
}

void TriggerHurt::SetDamage( Event *ev )
{
	damage = ev->GetFloat( 1 );
}

void TriggerHurt::Hurt( Event *ev )
{
	Entity *other;
	
	other = ev->GetEntity( 1 );
	
	if ( ( damage != 0 ) && !other->deadflag && !( other->flags & FL_GODMODE ) )
	{
		other->Damage( this, world, damage, other->origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR|DAMAGE_NO_SKILL, damage_type );
	}
}

/*****************************************************************************/
/*QUAKED trigger_exit (1 0 0) ?

When the player touches this, an exit icon will be displayed in his hud.
This is to inform him that he is near an exit.

"triggerable" turn trigger on
"nottriggerable" turn trigger off

******************************************************************************/

