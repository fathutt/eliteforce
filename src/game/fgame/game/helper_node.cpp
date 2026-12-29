//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/helper_node.cpp                            $
// $Revision:: 50                                                             $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 2001 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//


#include "_pch_cpp.h"
//#include "g_local.h"
#include "helper_node.h"
#include "actor.h"

extern Event EV_SpawnFlags;
//
//======================================
// Helper Node Event Declaration
//======================================
//

Event EV_HelperNodeController_SendEvent
(
	"sendevent",
	EV_DEFAULT,
	"ssSSSSSSS",
	"targetname eventName token1 token2 token3 token4 token5 token6 token7",
	"Sends the event to the specified node"
);
Event EV_HelperNode_SetNodeAnim
(
	"setnodeanim",
	EV_SCRIPTONLY,
	"s",
	"animation",
	"Sets the animation that will be played by the actor on this node"
);
Event EV_HelperNode_SetNodeEntryThread
(
	"setnodeentrythread",
	EV_SCRIPTONLY,
	"s",
	"thread",
	"Sets the thread that will be called by the actor when it reaches this node"
);
Event EV_HelperNode_SetNodeExitThread
(
	"setnodeexitthread",
	EV_SCRIPTONLY,
	"s",
	"thread",
	"Sets the thread that will be called by the actor when it leaves this node"
);
Event EV_HelperNode_SetAnimCount
(
	"animcount",
	EV_SCRIPTONLY,
	"i",
	"num_times",
	"Sets the max number of times that an animation can be set on this node"
);
Event EV_HelperNode_SetAnimTarget
(
	"animtarget",
	EV_SCRIPTONLY,
	"s",
	"targetname",
	"Allows you to specify a target name to apply the animation to"
);
Event EV_HelperNode_SetAnimActive
(
	"animactive",
	EV_SCRIPTONLY,
	"b",
	"active",
	"Specifies if the animation component is active"
);
Event EV_HelperNode_SetCoverType
(
	"setcovertype",
	EV_SCRIPTONLY,
	"s",
	"cover_type",
	"Specifies the covertype of the node"
);
Event EV_HelperNode_SetCoverDirection
(
	"setcoverdir",
	EV_SCRIPTONLY,
	"s",
	"cover_dir",
	"Specifies the direction from the cover that the AI can attack"
);
Event EV_HelperNode_SetWait
(
	"wait",
	EV_SCRIPTONLY,
	"f",
	"time",
	"Makes a patrolling AI pause at this node for the specified time"
);
Event EV_HelperNode_SetWaitRandom
(
	"waitrandom",
	EV_SCRIPTONLY,
	"f",
	"max_time",
	"Makes a patrolling AI pause randomly for a min time of 1 to a max time of specified"
);
Event EV_HelperNode_WaitForAnim
(
	"waitforanim",
	EV_SCRIPTONLY,
	"b",
	"wait_for_anim",
	"Makes the AI wait until the anim is finished before finishing a behavior"
);
Event EV_HelperNode_SetKillTarget
(
	"attacktarget",
	EV_SCRIPTONLY,
	"s",
	"targetname",
	"Specifies a target for a sniping AI to attack"
);
Event EV_HelperNode_SetCustomType
(
	"setcustomtype",
	EV_SCRIPTONLY,
	"s",
	"type",
	"Specifies a custom helper node type"
);
Event EV_HelperNode_SetMaxKills
(
	"maxkills",
	EV_SCRIPTONLY,
	"i",
	"max_kills",
	"Specifies the maximum number of kills that can be done from this node"
);
Event EV_HelperNode_SetMinHealth
(
	"minhealth",
	EV_SCRIPTONLY,
	"f",
	"min_health",
	"Specifies the minimum health an actor is allowed to get to before leaving this node"
);
Event EV_HelperNode_SetMinEnemyRange
(
	"minenemyrange",
	EV_SCRIPTONLY,
	"f",
	"min_range",
	"Specifies the minimum range an enemy is allowed to get before actor leaves this node"
);
Event EV_HelperNode_SetActivationRange
(
	"activationrange",
	EV_SCRIPTONLY,
	"f",
	"activation_range",
	"Specifies the range an actor needs to be to consider using the node"
);
Event EV_HelperNode_SetPriority
(
	"priority",
	EV_SCRIPTONLY,
	"f",
	"priority",
	"Specfies the priority for this node"
);
Event EV_HelperNode_SetNodeID
(
	"nodeID",
	EV_SCRIPTONLY,
	"i",
	"node_id",
	"Assigns an ID to this node"
);
Event EV_HelperNode_SetCriticalChange
(
	"criticalchange",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Alerts the node to a critical change"
);
Event EV_HelperNode_SetDescriptor
( 
	"descriptor",
	EV_SCRIPTONLY,
	"s",
	"descriptorValue",
	"sets an additional descriptor for a node"
);
Event EV_HelperNode_SendCommand
(
	"sendnodecommand",
	EV_SCRIPTONLY,
	"s",
	"commandToSend",
	"sends an event to the user of the node"
);
Event EV_HelperNode_AddAnimation
(
	"addanim",
	EV_SCRIPTONLY,
	"ss",
	"anim waittype",
	"Adds an animation to the custom anim list"
);

//======================================
// Helper Node Container
//======================================

Container<HelperNode*> HelperNodes;

char CoverTypeStrings[ COVER_TYPE_TOTAL_NUMBER ][ 32 ] =
{
	"none",
	"crate",
	"wall"
};

char CoverDirStrings[ COVER_DIRECTION_TOTAL_NUMBER ][ 32 ] =
{
	"none",
	"left",
	"right",
	"all"
};

char DescriptorTypeStrings[ DESCRIPTOR_TOTAL_NUMBER ][ 32 ] =
{
	"none",
	"corridor"
};



//======================================
// Helper Node Initialization
//======================================
CLASS_DECLARATION( Entity, HelperNodeController, "helpernodecontroller" )
{
	{ &EV_HelperNodeController_SendEvent,				&HelperNodeController::SendEventToNode },

	{ NULL, NULL }
};

HelperNodeController::HelperNodeController()
{
	targetname = "nodecontroller";
}

HelperNodeController::~HelperNodeController()
{
}


void HelperNodeController::SendEventToNode( Event *ev )
{
	str nodeTargetName;	
	str eventName;
	Event *nodeEvent;
	HelperNode* node;
	int i;
	
	//First grab our node target and event
	nodeTargetName = ev->GetString( 1 );
	eventName	   = ev->GetString( 2 );
	
	node = NULL;
	//Now lets find our target
	for ( i = HelperNodes.NumObjects() ; i > 0 ; i-- )
	{
		node = HelperNodes.ObjectAt( i );
		if ( node->targetname == nodeTargetName )
			break;            
	}
	
	if ( !node )
		return;
	
	// Create our event
	nodeEvent = new Event( eventName.c_str() );
	if ( !nodeEvent )
		return;
	
	
	//Load our event with parameters	
	for ( i = 3 ; i <= ev->NumArgs() ; i++ ) //start at 3, because we burnt through the first 2 already
	{
		nodeEvent->AddToken( ev->GetToken( i ) );
	}
	
	node->ProcessEvent( nodeEvent );
}

//
// Class Declaration and Event Registration
//
CLASS_DECLARATION( Listener, HelperNode, "info_helpernode" )
{
	// Core Events
	{ &EV_SetTargetName,						&HelperNode::SetTargetName      },
	{ &EV_SetTarget,							&HelperNode::SetTarget          },
	{ &EV_SetAngle,								&HelperNode::SetAngle           },
	{ &EV_SetOrigin,							&HelperNode::SetOrigin          },
	{ &EV_SpawnFlags,							&HelperNode::SetFlags           },
	{ &EV_HelperNode_SetNodeAnim,				&HelperNode::SetAnim            },
	{ &EV_HelperNode_SetNodeEntryThread,		&HelperNode::SetEntryThread     },
	{ &EV_HelperNode_SetNodeExitThread,			&HelperNode::SetExitThread      },
	{ &EV_HelperNode_SetAnimCount,				&HelperNode::SetAnimCount       },
	{ &EV_HelperNode_SetAnimTarget,				&HelperNode::SetAnimTarget      },
	{ &EV_HelperNode_SetAnimActive,				&HelperNode::SetAnimActive      },
	{ &EV_HelperNode_SetCoverType,				&HelperNode::SetCoverType       },
	{ &EV_HelperNode_SetCoverDirection,			&HelperNode::SetCoverDir        },
	{ &EV_HelperNode_SetWait,					&HelperNode::SetWait            },
	{ &EV_HelperNode_SetWaitRandom,				&HelperNode::SetWaitRandom      },
	{ &EV_HelperNode_WaitForAnim,				&HelperNode::SetWaitForAnim     },
	{ &EV_HelperNode_SetKillTarget,				&HelperNode::SetKillTarget      },
	{ &EV_HelperNode_SetCustomType,				&HelperNode::SetCustomType      },
	{ &EV_HelperNode_SetMaxKills,				&HelperNode::SetMaxKills        },
	{ &EV_HelperNode_SetMinHealth,				&HelperNode::SetMinHealth       },
	{ &EV_HelperNode_SetMinEnemyRange,			&HelperNode::SetMinEnemyRange   },
	{ &EV_HelperNode_SetActivationRange,		&HelperNode::SetActivationRange },
	{ &EV_HelperNode_SetPriority,				&HelperNode::SetPriority        },
	{ &EV_HelperNode_SetNodeID,					&HelperNode::SetID              },
	{ &EV_HelperNode_SetCriticalChange,			&HelperNode::SetCriticalChange  },
	{ &EV_HelperNode_SetDescriptor,				&HelperNode::SetDescriptor      },
	{ &EV_HelperNode_SendCommand,				&HelperNode::SendCommand        },
	{ &EV_HelperNode_AddAnimation,				&HelperNode::AddAnimation       },
	{ NULL, NULL }
};


//
// Name:        HelperNode()
// Class:       HelperNode
//
// Description: Constructor
//
// Parameters:  None
//
// Returns:     None
//
HelperNode::HelperNode()
{
	if ( !LoadingSavegame )
	{
		AddHelperNodeToList( this );		
		_init();	
	}
}


//
// Name:        ~HelperNode()
// Class:        HelperNode
//
// Description:  Destructor
//
// Parameters:   None
//
// Returns:      None
//
HelperNode::~HelperNode()
{
	customAnimListEntry_t* checkEntry;
	
   	for ( int i = _customAnimList.NumObjects() ; i > 0 ; i-- )
	{
		checkEntry = _customAnimList.ObjectAt( i );
		delete checkEntry;
		checkEntry = NULL;
		_customAnimList.RemoveObjectAt( i );
	}
}


//
// Name:         _init()
// Class:        HelperNode
//
// Description:  Initializes default values
//
// Parameters:   None
//
// Returns:      None
//
void HelperNode::_init()
{
	_entryThread = "";
	_exitThread  = "";
	_anim        = "";
	_animtarget  = "";
	_killtarget  = "";
	
	// Default Value for _id means the node is open to everyone
	_id         = -1;
	
	// Default Value for _animcount means no maximum
	_animcount  = -1;
	
	// Default Value for _maxkills means no maximum
	_maxkills   = -1;
	
	
	_animactive     = true;
	_coveractive    = true;
	_waitrandom     = false;
	_waitforanim    = false;
	_criticalchange = false;
	
	_waittime        = 0.0f;
	_minhealth       = 0.0f;
	_minenemyrange   = 0.0f;
	_activationRange = 0.0f;
	_priority        = 0.0f;
	_lastUseTime		= 0.0f;
	
	_covertype  = COVER_TYPE_NONE;
	_coverdir   = COVER_DIRECTION_NONE;
	_descriptor = DESCRIPTOR_NONE;
	
	_reserved = false;   
	_nodeflags = 0;     
	
	_customAnimListIndex = 1;
	_usingCustomAnimList = false;
	_user = NULL;
	
}

//======================================
// Core Functionality
//======================================
void HelperNode::SetTarget( Event *ev )
{
	str name;
	name = ev->GetString( 1 );
	
	SetTarget(name);
}

void HelperNode::SetTargetName( Event *ev )
{
	str name;
	name = ev->GetString( 1 );
	
	SetTargetName(name);
}

void HelperNode::SetAngle( Event *ev )
{
	Vector movedir;
	
	movedir = G_GetMovedir( ev->GetFloat( 1 ) );
	SetAngle(movedir.toAngles());
}

void HelperNode::SetOrigin( Event *ev )
{
	Vector pos;
	pos = ev->GetVector( 1 );
	
	SetOrigin(pos);
}

void HelperNode::SetTarget( const str &name   )
{
	target = name;
}

void HelperNode::SetTargetName( const str &name   )
{
	targetname = name;
}

void HelperNode::SetAngle( const Vector &ang )
{
	angles = ang;   
}

void HelperNode::SetOrigin( const Vector &pos )
{
	origin = pos;
}

//======================================
// Helper Node Event Interface
//======================================

//
// Name:        SetThread()
// Class:       HelperNode
//
// Description: Calls SetEntryThread()
//
// Parameters:  Event *ev - Event containing the string
//
// Returns:     None
//
void HelperNode::SetEntryThread( Event *ev )
{
	SetEntryThread(ev->GetString( 1 ) );
}


//
// Name:        SetExitThread()
// Class:       HelperNode
//
// Description: Calls SetExitThread()
//
// Parameters:  Event *ev -- Event containing the string
//
// Returns:     None
//
void HelperNode::SetExitThread( Event *ev )
{
	SetExitThread(ev->GetString( 1 ) );   
}

//
// Name:        SetAnim()
// Class:       HelperNode
//
// Description: Calls SetAnim()
//
// Parameters:  Event *ev - Event containing the string
//
// Returns:     None
//
void HelperNode::SetAnim( Event *ev )
{
	SetAnim( ev->GetString( 1 ) );
}


//
// Name:        SetAnimTarget()
// Class:       HelperNode
//
// Description: Calls SetAnimTarget()
//
// Parameters:  Event *ev - Event containing the string
//
// Returns:     None
//
void HelperNode::SetAnimTarget( Event *ev )
{
	SetAnimTarget( ev->GetString( 1 ) );
}


//
// Name:        SetKillTarget()
// Class:       HelperNode
//
// Description: Calls SetKillTarget()
//
// Parameters:  Event *ev - Event contaning the string
//
// Returns:     None
//
void HelperNode::SetKillTarget( Event *ev )
{
	SetKillTarget( ev->GetString( 1 ) );
}


//
// Name:        SetCustomType()
// Class:       HelperNode
//
// Description: Calls SetCustomType()
//
// Parameters:  Event *ev - Event contaning the string
//
// Returns:     None
//
void HelperNode::SetCustomType( Event *ev )
{
	SetCustomType( ev->GetString( 1 ) );
}

//
// Name:        SetID()
// Class:       HelperNode
//
// Description: Calls SetID()
//
// Parameters:  Event *ev - Event containing the integer
//
// Returns:     None
//
void HelperNode::SetID( Event *ev )
{
	SetID(ev->GetInteger( 1 ) );
}


//
// Name:        SetAnimCount()
// Class:       HelperNode
//
// Description: Calls SetAnimCount()
//
// Parameters:  Event *ev - Event containing the integer
//
// Returns:     None
//
void HelperNode::SetAnimCount( Event *ev )
{
	SetAnimCount( ev->GetInteger( 1 ) );
}


//
// Name:        SetMaxKills()
// Class:       HelperNode
//
// Description: Calls SetMaxKills()
//
// Parameters:  Event *ev - Event containing the integer
//
// Returns:     None
//
void HelperNode::SetMaxKills( Event *ev )
{
	SetMaxKills( ev->GetInteger( 1 ) );
}


//
// Name:        SetWait()
// Class:       HelperNode
//
// Description: Calls SetWait()
//
// Parameters:  Event *ev - Event containing the float
//
// Returns:     None
//
void HelperNode::SetWait( Event *ev )
{
	SetWait( ev->GetFloat( 1 ) );
}


//
// Name:        SetWaitRandom()
// Class:       HelperNode
//
// Description: Calls SetWaitRandom()
//
// Parameters:  Event *ev - Event containing the float
//
// Returns:     None
//
void HelperNode::SetWaitRandom( Event *ev )
{
	SetWaitRandom( ev->GetFloat( 1 ) );
}


//
// Name:        SetWaitForAnim()
// Class:       HelperNode
//
// Description: Calls SetWaitForAnim()
//
// Parameters:  Event *ev
//
// Returns:     None
//
void HelperNode::SetWaitForAnim( Event *ev )
{
	SetWaitForAnim( ev->GetBoolean( 1 ) );
}


//
// Name:        SetCriticalChange()
// Class:       HelperNode
//
// Description: Calls SetCriticalChange()
//
// Parameters:  Event *ev
//
// Returns:     None
//
void HelperNode::SetCriticalChange( Event * )
{
	SetCriticalChange( true );
}


//
// Name:        SetDescriptor()
// Class:       HelperNode
//
// Description: Gets the enum for the string and calls
//              SetDescriptor()
//
// Parameters:  Event *ev -- The event containing the string
//
// Returns:     None
//
void HelperNode::SetDescriptor( Event *ev )
{
	str descriptor = ev->GetString( 1 );
	SetDescriptor( _DescriptorForString(descriptor) );
}


void HelperNode::SetPriority( Event *ev )
{
	float priority = ev->GetFloat( 1 );
	SetPriority( priority );
}

//
// Name:         SetMinHealth()
// Class:        HelperNode
//
// Description:  Calls SetMinHealth()
//
// Parameters:   Event *ev - Event containing the float
//
// Returns:      None
//
void HelperNode::SetMinHealth( Event *ev )
{
	SetMinHealth( ev->GetFloat( 1 ) );
}


//
// Name:        SetMinEnemyRange()
// Class:       HelperNode
//
// Description: Calls SetMinEnemyRange()
//
// Parameters:  Event *ev - Event containing the float
//
// Returns:     None
//
void HelperNode::SetMinEnemyRange( Event *ev )
{
	SetMinEnemyRange( ev->GetFloat( 1 ) );
}


void HelperNode::SetActivationRange( Event *ev )
{	
	SetActivationRange( ev->GetFloat( 1 ) );	
}

//
// Name:        SetFlags()
// Class:       HelperNode
//
// Description: Calls SetFlags()
//
// Parameters:  Event *ev - Event containing the float
//
// Returns:     None
//
void HelperNode::SetFlags( Event *ev )
{
	SetFlags(ev->GetInteger( 1 ) );
}


//
// Name:        SetAnimActive()
// Class:       HelperNode
//
// Description: Calls SetAnimActive()
//
// Parameters:  Event *ev - Event containing the boolean
//
// Returns:     None
//
void HelperNode::SetAnimActive( Event *ev )
{
	SetAnimActive(ev->GetBoolean( 1 ) );
}


//
// Name:        SetCoverActive()
// Class:       HelperNode
//
// Description: Calls SetCoverActive()
//
// Parameters:  Event *ev - Event containing the boolean
//
// Returns:     None
//
void HelperNode::SetCoverActive( Event *ev )
{
	SetCoverActive(ev->GetBoolean( 1 ) );
}

//
// Name:        SetCoverType()
// Class:       HelperNode
//
// Description: Calls SetCoverType()
//
// Parameters:  Event *ev - Event containing the string
//
// Returns:     None
//
void HelperNode::SetCoverType( Event *ev )
{
	CoverType_t coverType;
	coverType = _CoverTypeForString( ev->GetString( 1 ) );
	
	SetCoverType(coverType);
}


//
// Name:        SetCoverDir()
// Class:       HelperNode
//
// Description: Calls SetCoverDir()
//
// Parameters:  Event *ev - Event containing the string
//
// Returns:     None
//
void HelperNode::SetCoverDir( Event *ev )
{  
	CoverDirection_t coverDir;
	coverDir = _CoverDirectionForString( ev->GetString( 1 ) );
	
	SetCoverDir(coverDir);
}

//======================================
// Helper Node Mutators
//======================================

//
// Name:        SetEntryThread()
// Class:       HelperNode
//
// Description: Sets the _entryThread variable
//
// Parameters:  const str& thread - the thread to set
//
// Returns:     None
//
void HelperNode::SetEntryThread( const str& thread )
{
	_entryThread = thread;
}


//
// Name:        SetExitThread()
// Class:       HelperNode
//
// Description: Sets the _exitThread variable
//
// Parameters:  const str& thread - the thread to set
//
// Returns:     None
//

void HelperNode::SetExitThread( const str& thread )
{
	_exitThread = thread;
}

//
// Name:        SetAnim()
// Class:       HelperNode
//
// Description: Sets the _anim variable
//
// Parameters:  const str& anim
//
// Returns:     None
//
void HelperNode::SetAnim( const str& anim )
{
	_anim = anim;
}


//
// Name:        SetAnimTarget()
// Class:       HelperNode
//
// Description: Sets the _animtarget variable
//
// Parameters:  const str& animtarget
//
// Returns:     None
//
void HelperNode::SetAnimTarget( const str& animtarget )
{
	_animtarget = animtarget;
}


//
// Name:        SetKillTarget()
// Class:       HelperNode
//
// Description: Sets the _killtarget variable
//
// Parameters:  const str& killtarget
//
// Returns:     None
//
void HelperNode::SetKillTarget( const str& killtarget )
{
	_killtarget = killtarget;
}


//
// Name:        SetCustomType()
// Class:       HelperNode
//
// Description: Sets the _customType variable
//
// Parameters:  const str& customtype
//
// Returns:     None
//
void HelperNode::SetCustomType( const str& customtype )
{
	_customType = customtype;
}

//
// Name:        SetID()
// Class:       HelperNode
//
// Description: Sets the _id variable
//
// Parameters:  int ID - The id to set
//
// Returns:     None
//
void HelperNode::SetID( int ID )
{
	_id = ID;
}


//
// Name:        SetAnimCount()
// Class:       HelperNode
//
// Description: Sets the _animcount variable
//
// Parameters:  int animcount
//
// Returns:     None
//
void HelperNode::SetAnimCount( int animcount ) 
{
	_animcount = animcount;
}


//
// Name:        SetMaxKills()
// Class:       HelperNode
//
// Description: Sets the _maxkills variable
//
// Parameters:  int maxkills
//
// Returns:     None
//
void HelperNode::SetMaxKills( int maxkills ) 
{  
	_maxkills = maxkills;
}

//
// Name:        SetWait()
// Class:       HelperNode
//
// Description: Sets the _wait variable
//
// Parameters:  float wait
//
// Returns:     None
//
void HelperNode::SetWait( float wait )
{
	_waittime = wait;
}

//
// Name:        SetWaitRandom()
// Class:       HelperNode
//
// Description: Sets the _wait variable, and sets _waitRandom to true;
//
// Parameters:  float wait
//
// Returns:     None
//
void HelperNode::SetWaitRandom( float wait )
{
	_waittime = wait;
	_waitrandom = true;
}


//
// Name:        SetWaitForAnim()
// Class:       HelperNode
//
// Description: Sets the _waitforanim variable
//
// Parameters:  qboolean wait
//
// Returns:     None
//
void HelperNode::SetWaitForAnim(qboolean wait)
{
	_waitforanim = wait;
}

//
// Name:        SetMinHealth()
// Class:       HelperNode
//
// Description: Sets _minhealth variable
//
// Parameters:  float health - The health to set
//
// Returns:     None
//
void HelperNode::SetMinHealth( float health )
{
	_minhealth = health;
}


//
// Name:        SetMinEnemyRange()
// Class:       HelperNode
//
// Description: Sets _minenemyrange variable
//
// Parameters:  float range - The range to set
//
// Returns:     None
//
void HelperNode::SetMinEnemyRange( float range )
{
	_minenemyrange = range;
}

void HelperNode::SetActivationRange( float range )
{
	_activationRange = range;
}

//
// Name:        SetAnimActive()
// Class:       HelperNode
//
// Description: Sets the _animactive variable
//
// Parameters:  qboolean animactive
//
// Returns:     None
//
void HelperNode::SetAnimActive( qboolean animactive )
{
	_animactive = animactive;
}


//
// Name:        SetCoverActive()
// Class:       HelperNode
//
// Description: Sets the _coveractive variable
//
// Parameters:  qboolean coveractive
//
// Returns:     None
//
void HelperNode::SetCoverActive( qboolean coveractive )
{
	_coveractive = coveractive;
}

//
// Name:        SetCoverType()
// Class:       HelperNode
//
// Description: Sets the _covertype variable
//
// Parameters:  CoverType_t covertype
//
// Returns:     None
//
void HelperNode::SetCoverType( CoverType_t covertype )
{
	_covertype = covertype;
}


//
// Name:        SetCoverDir()
// Class:       HelperNode
//
// Description: Sets the _coverdir variable
//
// Parameters:  CoverDirection_t coverdir
//
// Returns:     None
//
void HelperNode::SetCoverDir( CoverDirection_t coverdir )
{
	_coverdir = coverdir;
}


//
// Name:        SetCriticalChange()
// Class:       HelperNode
//
// Description: Sets the _criticalchange variable
//
// Parameters:  qboolean change
//
// Returns:     None
//
void HelperNode::SetCriticalChange( qboolean change )
{
	_criticalchange = change;
}


//
// Name:        SetDescriptor()
// Class:       HelperNode
//
// Description: Sets the _descriptor variable
//
// Parameters:  NodeDescriptorType_t descriptor
//
// Returns:     None
//
void HelperNode::SetDescriptor( NodeDescriptorType_t descriptor )
{
	_descriptor = descriptor;
}

void HelperNode::SetPriority( float priority )
{
	_priority = priority;
}

//
// Name:        SetFlags()
// Class:       HelperNode
//
// Description: Sets the NodeFlags
//
// Parameters:  unsigned int flags - the integer mask of the flags
//
// Returns:     None
//
void HelperNode::SetFlags( unsigned int flags )
{
	_nodeflags = flags;
}


//======================================
// Helper Node Accessors
//======================================

//
// Name:        GetEntryThread()
// Class:       HelperNode
//
// Description: Returns the _thread variable
//
// Parameters:  None
//
// Returns:     _entryThread
//
const str& HelperNode::GetEntryThread()
{
	return _entryThread;
}


//
// Name:        GetExitThread()
// Class:       HelperNode
//
// Description: Returns the _exitThread
//
// Parameters:  None
//
// Returns:     _exitThread
//
const str& HelperNode::GetExitThread()
{
	return _exitThread;
}

//
// Name:        GetAnim()
// Class:       HelperNode
//
// Description: Returns the _anim variable
//
// Parameters:  None
//
// Returns:     _anim
//
const str& HelperNode::GetAnim()
{
	return _anim;
}


//
// Name:         GetAnimTarget()
// Class:        HelperNode
//
// Description:  Returns _animtarget variable
//
// Parameters:   None
//
// Returns:      _animtarget
//
const str& HelperNode::GetAnimTarget()
{
	return _animtarget;
}


//
// Name:        GetKillTarget()
// Class:       HelperNode
//
// Description: Returns _killtarget variable
//
// Parameters:  None
//
// Returns:     _killtarget
//
const str& HelperNode::GetKillTarget()
{
	return _killtarget;
}


//
// Name:        GetCustomType()
// Class:       HelperNode
//
// Description: Returns _customType variable
//
// Parameters:  None
//
// Returns:     _customType
//
const str& HelperNode::GetCustomType()
{
	return _customType;
}

//
// Name:        GetID()
// Class:       HelperNode
//
// Description: Returns _id variable
//
// Parameters:  None
//
// Returns:     _id
//
