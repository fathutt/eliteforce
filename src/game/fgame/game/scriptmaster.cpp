//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/scriptmaster.cpp                              $
// $Revision:: 13                                                             $
//   $Author:: Steven                                                         $
//     $Date:: 10/04/02 1:32p                                                 $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Script masters are invisible entities that are spawned at the begining of each
// map.  They simple parse the script and send commands to the specified objects
// at the apropriate time.  Using a combination of simple commands, very complex
// scripted events can occur.
//

#include "_pch_cpp.h"
#include "class.h"
#include "scriptmaster.h"
#include "container.h"
#include "scriptvariable.h"
#include "misc.h"
#include "specialfx.h"
#include "worldspawn.h"
#include "program.h"
#include "interpreter.h"
#include "globalcmd.h"


Program program;

ScriptVariableList gameVars;
ScriptVariableList levelVars;

//static ScriptVariablePtr GameTime = NULL;

/* Event EV_ProcessCommands
	(
	"processCommands",
	EV_DEFAULT,
	NULL,
	NULL,
	"Not used."
	);
Event EV_Script_NewOrders
	(
	"newOrders",
	EV_DEFAULT,
	NULL,
	NULL,
	"Inform script that it is about to get new orders."
	);
Event EV_ScriptThread_Execute
	(
	"execute",
	EV_DEFAULT,
	NULL,
	NULL,
	"Execute the thread."
	);
Event EV_ScriptThread_Callback
	(
	"script_callback",
	EV_DEFAULT,
	"ese",
	"slave name other",
	"Script callback."
	);
Event EV_ScriptThread_ThreadCallback
	(
	"thread_callback",
	EV_DEFAULT,
	NULL,
	NULL,
	"Thread callback."
	);
Event EV_ScriptThread_VariableCallback
	(
	"variable_callback",
	EV_DEFAULT,
	NULL,
	NULL,
	"Variable callback."
	);
Event EV_ScriptThread_DeathCallback
	(
	"death_callback",
	EV_DEFAULT,
	NULL,
	NULL,
	"Death callback."
	);
Event EV_ScriptThread_CreateThread
	(
	"thread",
	EV_DEFAULT,
	"s",
	"label",
	"Creates a thread starting at label."
	);
Event EV_ScriptThread_TerminateThread
	(
	"terminate",
	EV_DEFAULT,
	"i",
	"thread_number",
	"Terminates the specified thread or the current one if none specified."
	);
Event EV_ScriptThread_ControlObject
	(
	"control",
	EV_DEFAULT,
	"e",
	"object",
	"Not used."
	);
Event EV_ScriptThread_Goto
	(
	"goto",
	EV_DEFAULT,
	"s",
	"label",
	"Goes to the specified label."
	);
Event EV_ScriptThread_Pause
	(
	"pause",
	EV_DEFAULT,
	NULL,
	NULL,
	"Pauses the thread."
	);
Event EV_ScriptThread_Wait
	(
	"wait",
	EV_DEFAULT,
	"f",
	"wait_time",
	"Wait for the specified amount of time."
	);
Event EV_ScriptThread_WaitFor
	(
	"waitFor",
	EV_DEFAULT,
	"e",
	"ent",
	"Wait for the specified entity."
	);
Event EV_ScriptThread_WaitForThread
	(
	"waitForThread",
	EV_DEFAULT,
	"i",
	"thread_number",
	"Wait for the specified thread."
	);
Event EV_ScriptThread_WaitForVariable
	(
	"waitForVariable",
	EV_DEFAULT,
	"s",
	"variable_name",
	"Wait for the specified variable."
	);
Event EV_ScriptThread_WaitForDeath
	(
	"waitForDeath",
	EV_DEFAULT,
	"s",
	"name",
	"Wait for death."
	);
Event EV_ScriptThread_WaitForSound
	(
	"waitForSound",
	EV_DEFAULT,
	"sf",
	"sound_name delay",
	"Wait for end of the named sound plus an optional delay."
	);
Event EV_ScriptThread_WaitForDialog
	(
	"waitForDialog",
	EV_DEFAULT,
	"eF",
	"actor additional_delay",
	"Wait for end of the dialog for the specified actor.\n"
   "If additional_delay is specified, than the actor will\n"
   "wait the dialog length plus the delay."
	);
Event EV_ScriptThread_WaitForPlayer
	(
	"waitForPlayer",
	EV_DEFAULT,
	NULL,
	NULL,
	"Wait for player to be ready."
	);
Event EV_ScriptThread_End
	(
	"end",
	EV_DEFAULT,
	NULL,
	NULL,
	"End the thread."
	);
Event EV_ScriptThread_Print
	(
	"print",
	EV_DEFAULT,
	"s",
	"string",
	"Prints a string."
	);
Event EV_ScriptThread_PrintInt
	(
	"printint",
	EV_DEFAULT,
	"i",
	"integer",
	"Print integer."
	);
Event EV_ScriptThread_PrintFloat
	(
	"printfloat",
	EV_DEFAULT,
	"f",
	"float",
	"Prints a float.");
Event EV_ScriptThread_PrintVector
	(
	"printvector",
	EV_DEFAULT,
	"v",
	"vector",
	"Prints a vector."
	);
Event EV_ScriptThread_NewLine
	(
	"newline",
	EV_DEFAULT,
	NULL,
	NULL,
	"Prints a newline."
	);
Event EV_ScriptThread_Assert
	(
	"assert",
	EV_DEFAULT,
	"f",
	"value",
	"Assert if value is 0."
	);
Event EV_ScriptThread_Break
	(
	"break",
	EV_DEFAULT,
	NULL,
	NULL,
	"Asserts so that we can break back into the debugger from script."
	);
Event EV_ScriptThread_Clear
	(
	"clear",
	EV_DEFAULT,
	"s",
	"var_group",
	"Clears the specified var group."
	);
Event EV_ScriptThread_Trigger
	(
	"trigger",
	EV_DEFAULT,
	"s",
	"name",
	"Trigger the specified target or entity."
	);
Event EV_ScriptThread_Spawn
	(
	"spawn",
	EV_CHEAT,
	"sSSSSSSSS",
	"entityname keyname1 value1 keyname2 value2 keyname3 value3 keyname4 value4",
	"Spawn the specified entity."
	);
Event EV_ScriptThread_Map
	(
	"map",
	EV_DEFAULT,
	"s",
	"map_name",
	"Starts the specified map."
	);
Event EV_ScriptThread_SetCvar
	(
	"setcvar",
	EV_DEFAULT,
	"ss",
	"cvar_name value",
	"Sets the value of the specified cvar."
	);
Event EV_ScriptThread_CueCamera
	(
	"cuecamera",
	EV_DEFAULT,
	"eF",
	"entity switchTime",
	"Cue the camera. If switchTime is specified, then the camera\n"
   "will switch over that length of time."
	);
Event EV_ScriptThread_CuePlayer
	(
	"cueplayer",
	EV_DEFAULT,
   "F",
   "switchTime",
	"Go back to the normal camera. If switchTime is specified,\n"
   "then the camera will switch over that length of time."
	);
Event EV_ScriptThread_FreezePlayer
	(
	"freezeplayer",
	EV_DEFAULT,
	NULL,
	NULL,
	"Freeze the player."
	);
Event EV_ScriptThread_ReleasePlayer
	(
	"releaseplayer",
	EV_DEFAULT,
	NULL,
	NULL,
	"Release the player."
	);
Event EV_ScriptThread_FakePlayer
	(
	"fakeplayer",
	EV_DEFAULT,
	NULL,
   NULL,
	"Will create a fake version of the player, hide the real one and\n"
   "call the fake one 'fakeplayer'."
	);
Event EV_ScriptThread_RemoveFakePlayer
	(
	"removefakeplayer",
	EV_DEFAULT,
   NULL,
   NULL,
	"Will delete the fake version of the player, un-hide the real one and\n"
   "return to the normal game"
	);

Event EV_ScriptThread_KillEnt
	(
	"killent",
	EV_CHEAT,
	"i",
	"ent_num",
	"Kill the specified entity."
	);
Event EV_ScriptThread_KillClass
	(
	"killclass",
	EV_CHEAT,
	"sI",
	"class_name except",
	"Kills everything in the specified class except for the specified entity (optional)."
	);
Event EV_ScriptThread_RemoveEnt
	(
	"removeent",
	EV_CHEAT,
	"i",
	"ent_num",
	"Removes the specified entity."
	);
Event EV_ScriptThread_RemoveClass
	(
	"removeclass",
	EV_CHEAT,
	"sI",
	"class_name except",
	"Removes everything in the specified class except for the specified entity (optional)."
	);

// client/server flow control

Event EV_ScriptThread_ServerOnly
	(
	"server",
	EV_DEFAULT,
	"SSSSSS",
	"arg1 arg2 arg3 arg4 arg5 arg6",
	"Server only command."
	);
Event EV_ScriptThread_ClientOnly
	(
	"client",
	EV_DEFAULT,
	"SSSSSS",
	"arg1 arg2 arg3 arg4 arg5 arg6",
	"Client only command."
	);
Event EV_ScriptThread_StuffCommand
	(
	"stuffcmd",
	EV_DEFAULT,
	"SSSSSS",
	"arg1 arg2 arg3 arg4 arg5 arg6",
	"Server only command."
	);

//
// world stuff
//
Event EV_ScriptThread_RegisterAlias
	(
	"alias",
	EV_DEFAULT,
	"ssSSSS",
	"alias_name real_name arg1 arg2 arg3 arg4",
	"Sets up an alias."
	);
Event EV_ScriptThread_RegisterAliasAndCache
	(
	"aliascache",
	EV_DEFAULT,
	"ssSSSS",
	"alias_name real_name arg1 arg2 arg3 arg4",
	"Sets up an alias and caches the resourse."
	);
Event EV_ScriptThread_SetCinematic
	(
	"cinematic",
	EV_DEFAULT,
	NULL,
	NULL,
	"Turns on cinematic."
	);
Event EV_ScriptThread_SetNonCinematic
	(
	"noncinematic",
	EV_DEFAULT,
	NULL,
	NULL,
	"Turns off cinematic."
	);
Event EV_ScriptThread_SetAllAIOff
	(
	"all_ai_off",
	EV_DEFAULT,
	NULL,
	NULL,
	"Turns all AI off."
	);
Event EV_ScriptThread_SetAllAIOn
	(
	"all_ai_on",
	EV_DEFAULT,
	NULL,
	NULL,
	"Turns all AI back on."
	);
Event EV_ScriptThread_SetSkipThread
	(
	"skipthread",
	EV_DEFAULT,
	"s",
	"thread_name",
	"Set the thread to skip."
	);

// Precache specific
Event EV_ScriptThread_Precache_Cache
	(
	"cache",
	EV_DEFAULT,
	"s",
	"resource_name",
	"Cache the specified resource."
	);
// fades for movies
Event EV_ScriptThread_FadeIn
	(
	"fadein",
	EV_DEFAULT,
	"fffffI",
	"time red green blue alpha mode",
	"Sets up fadein in values."
	);
Event EV_ScriptThread_FadeOut
	(
	"fadeout",
	EV_DEFAULT,
	"fffffI",
	"time red green blue alpha mode",
	"Sets up fadeout values."
	);
Event EV_ScriptThread_FadeSound
	(
	"fadesound",
	EV_DEFAULT,
	"f",
	"time",
	"fades the sound out over the given time."
	);
Event EV_ScriptThread_CameraCommand
	(
	"cam",
	EV_DEFAULT,
	"sSSSSSS",
	"command arg1 arg2 arg3 arg4 arg5 arg6",
	"Processes a camera command."
	);

// music command
Event EV_ScriptThread_MusicEvent
	(
	"music",
	EV_DEFAULT,
	"sS",
	"current fallback",
	"Sets the current and fallback (optional) music moods."
	);
Event EV_ScriptThread_ForceMusicEvent
	(
	"forcemusic",
	EV_DEFAULT,
	"sS",
	"current fallback",
	"Forces the current and fallback (optional) music moods."
	);
Event EV_ScriptThread_MusicVolumeEvent
	(
	"musicvolume",
	EV_DEFAULT,
	"ff",
	"volume fade_time",
	"Sets the volume and fade time of the music."
	);
Event EV_ScriptThread_RestoreMusicVolumeEvent
	(
	"restoremusicvolume",
	EV_DEFAULT,
	"f",
	"fade_time",
	"Restores the music volume to its previous value."
	);
Event EV_ScriptThread_SoundtrackEvent
	(
	"soundtrack",
	EV_DEFAULT,
	"s",
	"soundtrack_name",
	"Changes the soundtrack."
	);
Event EV_ScriptThread_RestoreSoundtrackEvent
	(
	"restoresoundtrack",
	EV_DEFAULT,
	NULL,
	NULL,
	"Restores the soundtrack to the previous one."
	);
Event EV_ScriptThread_ClearFade
   (
   "clearfade",
   EV_DEFAULT,
   NULL,
   NULL,
   "Clear the fade from the screen"
   );
Event EV_ScriptThread_Letterbox
	(
	"letterbox",
	EV_DEFAULT,
	"f",
	"time",
	"Puts the game in letterbox mode."
	);
Event EV_ScriptThread_ClearLetterbox
	(
	"clearletterbox",
	EV_DEFAULT,
	"f",
   "time",
	"Clears letterbox mode."
	);
Event EV_ScriptThread_SetDialogScript
   (
   "setdialogscript" ,
   EV_DEFAULT,
   "s",
   "dialog_script",
   "Set the script to be used when dialog:: is used"
   );

Event EV_ScriptThread_SetLightStyle
   (
   "setlightstyle" ,
   EV_DEFAULT,
   "is",
   "lightstyleindex lightstyledata",
   "Set up the lightstyle with lightstyleindex to the specified data"
   );

Event EV_ScriptThread_KillThreadEvent
   (
   "killthread",
   EV_DEFAULT,
   "s",
   "threadName",
   "kills all threads starting with the specified name"
   );

Event EV_ScriptThread_SetThreadNameEvent
   (
   "threadname",
   EV_DEFAULT,
   "s",
   "threadName",
   "sets the name of the thread"
   );

Event EV_ScriptThread_CenterPrint
   (
   "centerprint",
   EV_DEFAULT,
   "s",
   "stuffToPrint",
   "prints the included message in the middle of all player's screens"
   );

Event EV_ScriptThread_LocationPrint
   (
   "locprint",
   EV_DEFAULT,
   "iis",
   "xoffset yoffset stuffToPrint",
   "prints the included message in the specified location of all player's screens"
   );

Event EV_ScriptThread_MissionFailed
   (
   "missionfailed",
   EV_DEFAULT,
   NULL,
   NULL,
   "Makes the player fail their mission, level restarts."
   );
Event EV_ScriptThread_ArenaCommand
   (
   "arena",
   EV_DEFAULT,
   "dsSSSSSS",
   "arenanum command arg1 arg2 arg3 arg4 arg5 arg6",
   "Send a command to the specified arena"
   );


CLASS_DECLARATION( Class, ThreadMarker, NULL )
	{
		{ NULL, NULL }
	}; */

ScriptMaster Director;

CLASS_DECLARATION( Listener, ScriptMaster, NULL )
{
	{ NULL, NULL }
};

ScriptMaster::ScriptMaster()
{
	threadIndex		= 0;
	currentThread	= NULL;
	player_ready = false;
}

ScriptMaster::~ScriptMaster()
{
	/* if ( GameTime )
	{
		gameVars.RemoveVariable( GameTime );
		GameTime = NULL;
	} */
	CloseScript();
}

void ScriptMaster::CloseScript( void )
{
	KillThreads();
	ScriptLib.CloseScripts();
	/* if ( GameTime )
	{
		gameVars.RemoveVariable( GameTime );
		GameTime = NULL;
	} */
}

void ScriptMaster::KillThreads( void )
{
	int i;
	int num;
	
	num = Threads.NumObjects();
	
	// Clear the waitfor's from each thread before deleting
	// so they don't get triggered.
	for( i = num; i > 0; i-- )
	{
		Threads.ObjectAt( i )->ClearWaitFor();
	}
	
	for( i = num; i > 0; i-- )
	{
		delete Threads.ObjectAt( i );
	}
	
	Threads.FreeObjectList();
	
	threadIndex	= 0;
	currentThread = NULL;
}

qboolean ScriptMaster::NotifyOtherThreads( int num )
{
	CThread *thread1;
	CThread *thread2;
	int i;
	int n;
	Event *ev;
	
	thread1 = GetThread( num );
	assert( thread1 );
	n = Threads.NumObjects();
	for( i = 1; i <= n; i++ )
	{
		thread2 = Threads.ObjectAt( i );
		assert( thread2 );
		if ( thread2->WaitingOnThread() == thread1 )
		{
			ev = new Event( EV_ScriptThread_ThreadCallback );
			ev->SetThread( thread1 );
			thread2->ProcessEvent( ev );
			
			return true;
		}
	}
	return false;
}

void ScriptMaster::DeathMessage( const char *name )
{
	CThread         *thread;
	Event                *ev;
	int                  i,n;
	
	// Look for threads that are waiting for this name
	n = Threads.NumObjects();
	for( i = 1; i <= n; i++ )
	{
		const char *waiting;
		thread = Threads.ObjectAt( i );
		assert( thread );
		if (thread)
		{
			waiting = thread->WaitingOnDeath();
			if (waiting)
            {
				if (!strcmp(waiting, name))
				{
					ev = new Event( EV_ScriptThread_DeathCallback );
					thread->ProcessEvent(ev);
				}
            }
		}
	}
}

void ScriptMaster::PlayerSpawned( void )
{
	CThread         *thread;
	int                  i,n;
	
	player_ready = true;
	// Look for threads that are waiting for the player
	n = Threads.NumObjects();
	for( i = 1; i <= n; i++ )
	{
		thread = Threads.ObjectAt( i );
		assert( thread );
		if (thread)
		{
			if ( thread->WaitingOnPlayer() )
            {
				thread->ClearWaitFor();
				thread->DelayedStart( 0.0f );
            }
		}
	}
}

void ScriptMaster::KillThread( const str &name )
{
	int i;
	int num;
	int len;
	const char * ptr;
	CThread *thread;
	bool useWildCard;
	
	
	useWildCard = false;
	len = 0;
	// see if the name uses a wild card
	ptr = strchr( name.c_str(), '*' );
	if ( ptr )
	{
		len = ptr - name.c_str();
		useWildCard = true;
	}
	
	// kill only those threads whose name matches name
	num = Threads.NumObjects();
	
	// Clear the waitfor's from each thread before deleting
	// so they don't get triggered.
	for( i = num; i > 0; i-- )
	{
		thread = Threads.ObjectAt( i );
		int result;
		
		//With the wild card used, we want to delete any matches of the thread
		//name
		if(useWildCard == true)
		{
			result = strnicmp( thread->ThreadName(), name.c_str(), len );
		}
		else
		{
			//if the wild card is not active, then we want the exact thread
			//name
			result = stricmp( thread->ThreadName(), name.c_str());
		}
		
		//if the result is 0, then we have found a thread to delete.
		if ( result == 0 )
		{
			thread->ClearWaitFor();
			if ( currentThread == thread )
			{
				SetCurrentThread( NULL );
			}
			delete thread;         		   
		}
	}
}

qboolean ScriptMaster::KillThread( int num )
{
	CThread *thread;
	
	// Must be safely reentryable so that the thread destructor can tell us that it's being deleted.
	thread = GetThread( num );
	if ( thread )
	{
		thread->ClearWaitFor();
		if ( currentThread == thread )
		{
			SetCurrentThread( NULL );
		}
		delete thread;
		
		return true;
	}
	
	return false;
}

qboolean ScriptMaster::RemoveThread( int num )
{
	CThread *thread;
	int i;
	int n;
	
	// Must be safely reentryable so that the thread destructor can tell us that it's being deleted.
	n = Threads.NumObjects();
	for( i = n; i > 0; i-- )
	{
		thread = Threads.ObjectAt( i );
		assert( thread );
		if ( thread )
		{
			if ( thread->ThreadNum() == num )
			{
				Threads.ObjectAt( i )->ClearWaitFor();
				Threads.RemoveObjectAt( i );
				if ( currentThread == thread )
				{
					SetCurrentThread( NULL );
				}
				return true;
			}
		}
	}
	
	return false;
}

CThread *ScriptMaster::CurrentThread( void )
{
	return currentThread;
}

void ScriptMaster::SetCurrentThread( CThread *thread )
{
	currentThread = thread;
}

CThread *ScriptMaster::CreateThread( Program *program )
{
	CThread *thread;
	
	thread = new CThread;
	
	thread->program = program;
	Threads.AddObject( thread );
	
	return thread;	
}

CThread *ScriptMaster::CreateThread( const char *label, Program *program )
{
	CThread *thread;
	int threadnum;
	
	thread = new CThread;
	thread->program = program;
	
	threadnum = GetUniqueThreadNumber();
	Threads.AddObject( thread );
	
	if ( !thread->Setup( threadnum, label ) )
	{
		KillThread( threadnum );
		return NULL;
	}
	
	return thread;
}

CThread *ScriptMaster::CreateThread( void )
{
	CThread *thread;
	
	thread = new CThread;
	
	thread->SetThreadNum( GetUniqueThreadNumber() );
	Threads.AddObject( thread );
	
	return thread;
}

CThread *ScriptMaster::CreateThread( const char *label )
{
	CThread *thread;
	int threadnum;
	
	thread = new CThread;
	
	threadnum = GetUniqueThreadNumber();
	Threads.AddObject( thread );
	
	if ( !thread->Setup( threadnum, label ) )
	{
		KillThread( threadnum );
		return NULL;
	}
	
	return thread;
}

CThread *ScriptMaster::GetThread( int num )
{
	int i;
	int n;
	CThread *thread;
	
	n = Threads.NumObjects();
	for( i = 1; i <= n; i++ )
	{
		thread = Threads.ObjectAt( i );
		assert( thread );
		if ( thread )
		{
			if ( thread->ThreadNum() == num )
			{
				return thread;
			}
		}
	}
	
	return NULL;
}

int ScriptMaster::GetUniqueThreadNumber( void )
{
	do
	{
		threadIndex++;
		if ( threadIndex == 0 )
		{
			threadIndex = 1;
		}
	}
	while( GetThread( threadIndex ) );
	
	return threadIndex;
}

/* qboolean ScriptMaster::labelExists
	(
   GameScript * scr,
	const char *name
	)

	{
	return scr->labelExists( name );
	}

qboolean ScriptMaster::labelExists
	(
   const char *filename,
	const char *name
	)
	{
	GameScript *scr;

	scr = ScriptLib.GetScript( filename );
	if ( scr )
		{
   	return scr->labelExists( name );
		}

	return false;
	}

qboolean ScriptMaster::Goto
	(
   GameScript * scr,
	const char *name
	)

	{
	return scr->Goto( name );
	}

bool ScriptMaster::isVarGroup
	(
	const char *name
	)

	{
	const char *v;
	char	vargroup[ 20 ];
	int	len;

   assert( name );
   if ( !name )
      {
      return false;
      }

	v = strchr( name, '.' );
	if ( !v )
		{
		return false;
		}

	len = v - name;
	if ( len > sizeof( vargroup ) - 1 )
		{
		len = sizeof( vargroup ) - 1;
		}
	memset( vargroup, 0, sizeof( vargroup ) );
	strncpy( vargroup, name, len );

	if ( !strcmp( vargroup, "game" ) || !strcmp( vargroup, "level" ) ||
      !strcmp( vargroup, "local" ) || !strcmp( vargroup, "parm" ) )
		{
		return true;
		}

	return false;
	}

ScriptVariableList *ScriptMaster::GetVarGroup
	(
	const char *name
	)

	{
	ScriptVariableList *vars;
	const char *v;
	char	vargroup[ 20 ];
	int	len;

	v = strchr( name, '.' );
	if ( !v )
		{
		return NULL;
		}

	len = v - name;
	if ( len > sizeof( vargroup ) - 1 )
		{
		len = sizeof( vargroup ) - 1;
		}
	memset( vargroup, 0, sizeof( vargroup ) );
	strncpy( vargroup, name, len );

	vars = NULL;
	if ( !strcmp( vargroup, "game" ) )
		{
		vars = &gameVars;
		}
	else if ( !strcmp( vargroup, "level" ) )
		{
		vars = &levelVars;
		}
	else if ( !strcmp( vargroup, "local" ) && currentThread )
		{
		vars = currentThread->Vars();
		}
	else if ( !strcmp( vargroup, "parm" ) )
		{
		vars = &parmVars;
		}

	return vars;
	}

ScriptVariable *ScriptMaster::GetExistingVariable
	(
	const char *name
	)

	{
	ScriptVariableList	*vars;
	const char				*v;

	vars = GetVarGroup( name );
	if ( !vars )
		{
		return NULL;
		}

	v = strchr( name, '.' );
	if ( !v )
		{
		return NULL;
		}

	return vars->GetVariable( v + 1 );
	}

ScriptVariable *ScriptMaster::GetVariable
	(
	const char *name
	)

	{
	ScriptVariable			*var;
	ScriptVariableList	*vars;
	const char *v;

	var = GetExistingVariable( name );
	if ( !var )
		{
		vars = GetVarGroup( name );
		if ( !vars )
			{
			return NULL;
			}

		v = strchr( name, '.' );
		assert( v );
		var = vars->CreateVariable( v + 1, "" );
		}

	return var;
	} */



////////////////////////
//
// LIGHTSTYLE REPOSITORY
//
////////////////////////

LightStyleClass lightStyles;

CLASS_DECLARATION( Class, LightStyleClass, NULL )
{
	{ NULL, NULL }
};

void LightStyleClass::SetLightStyle( int index, const str &style )
{
	if ( ( index < 0 ) || ( index >= MAX_LIGHTSTYLES ) )
	{
		assert( 0 );
		return;
	}
	
	styles[ index ] = style;
	gi.SetLightStyle( index, style.c_str() );
}

void LightStyleClass::Archive( Archiver &arc )
{
	int i;
	
	for( i = 0; i < MAX_LIGHTSTYLES; i++ )
	{
		arc.ArchiveString( &styles[ i ] );
		if ( arc.Loading() && styles[ i ].length() )
		{
			gi.SetLightStyle( i, styles[ i ].c_str() );
		}
	}
}
