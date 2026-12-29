//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/soundman.cpp                              $
// $Revision:: 10                                                             $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Sound Manager
//

#include "_pch_cpp.h"
#include "entity.h"
#include "soundman.h"

SoundManager SoundMan;

CLASS_DECLARATION( Listener, SoundManager, NULL )
{
	{ NULL, NULL }
};

SoundManager::SoundManager()
{
	Init();
}

void SoundManager::Init( void )
{
	Reset();
}

void SoundManager::Reset( void )
{
	soundList.ClearObjectList();
}

void SoundManager::Load( void )
{
	str filename;
	int i;

	// get the name of the sound file from the world (native DF3 sound/maps/<map>.dfscript)
	filename = "sound/maps/";
	filename += level.mapname;
	for( i = filename.length() - 1; i >= 0; i-- )
	{
		if ( filename[ i ] == '.' )
		{
			filename[ i ] = 0;
			break;
		}
	}

	filename += ".dfscript";

	// If there isn't a script with the same name as the map, then don't try to load script
	if ( gi.FS_ReadFile( filename.c_str(), NULL, true ) != -1 )
	{
		Reset();
		level.consoleThread->Parse( filename.c_str() );
	}
}

void SoundManager::AddEntity( Entity * ent )
{
	if ( ent )
	{
		soundList.AddUniqueObject( ent );
	}
}
