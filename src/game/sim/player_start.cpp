//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/PlayerStart.cpp                           $
// $Revision:: 7                                                              $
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
// Player start location entity declarations
//

#include "_pch_cpp.h"
#include "entity.h"
#include "trigger.h"
#include "player_start.h"

/*****************************************************************************/
/*QUAKED info_player_start (0.75 0.75 0) (-16 -16 0) (16 16 96)

The normal starting point for a level.

"angle" - the direction the player should face
"thread" - the thread that should be called when spawned at this position

******************************************************************************/

Event EV_PlayerStart_SetThread
(
	"thread",
	EV_SCRIPTONLY,
	"s",
	"thread",
	"Set the thread to execute when this player start is used"
);

CLASS_DECLARATION( Entity, PlayerStart, "info_player_start" )
{
	{ &EV_SetAngle,								&PlayerStart::SetAngle },
	{ &EV_PlayerStart_SetThread,				&PlayerStart::SetThread },

	{ NULL, NULL }
};

void PlayerStart::SetAngle( Event *ev )
{
	angles = Vector( 0.0f, ev->GetFloat( 1 ), 0.0f );
}

void PlayerStart::SetThread( Event *ev )
{
	thread = ev->GetString( 1 );
}

str PlayerStart::getThread( void )
{
	return thread;
}
