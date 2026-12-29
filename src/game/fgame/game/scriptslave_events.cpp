// GAME-11: Decomposed from scriptslave.cpp
#include "_pch_cpp.h"
#include "class.h"
#include "mover.h"
#include "scriptmaster.h"
#include "scriptslave.h"
#include "sentient.h"
#include "item.h"
#include "gibs.h"
#include "explosion.h"
#include "equipment.h"
#include <qcommon/gameplaymanager.h>

void ScriptSlave::OnTrigger( Event *ev )
{
	const char *jumpto;
	
	triggerlabel = "";
	
	jumpto = ev->GetString( 1 );
	triggerthread = ev->GetThread();
	
	assert( jumpto && triggerthread );
	
	if ( triggerthread && !triggerthread->labelExists( jumpto ) )
	{
		ev->Error( "Label '%s' not found", jumpto );
		return;
	}
	
	triggerlabel = jumpto;
}

void ScriptSlave::NoTrigger( Event * )
{
	triggerlabel = "";
}

void ScriptSlave::TriggerFunc( Event *ev )
{
	Event *e;
	Entity *other;
	
	if ( triggerlabel.length() )
	{
		// since we use a SafePtr, the thread pointer will be NULL if the thread has ended
		// so we should just clear our label and continue
		if ( !triggerthread )
		{
			triggerlabel = "";
			return;
		}
		
		other = ev->GetEntity( 1 );
		
		setActivatingEntity( other );
		
		e = new Event( EV_ScriptThread_Callback );
		e->AddEntity( this );
		e->AddString( triggerlabel );
		e->AddEntity( other );
		
		triggerthread->ProcessEvent( e );
	}
}

void ScriptSlave::OnUse( Event *ev )
{
	const char *jumpto;
	
	uselabel = "";
	
	jumpto = ev->GetString( 1 );
	usethread = ev->GetThread();
	
	assert( jumpto && usethread );
	
	if ( usethread && !usethread->labelExists( jumpto ) )
	{
		ev->Error( "Label '%s' not found", jumpto );
		return;
	}
	
	uselabel = jumpto;
}

void ScriptSlave::NoUse( Event * )
{
	uselabel = "";
}

void ScriptSlave::UseFunc( Event *ev )
{
	Event *e;
	Entity *other;
	
	other = ev->GetEntity( 1 );
	
	// See if object == key
	
	if ( other->isSubclassOf( Equipment ) )
	{
		Equipment *equipment = (Equipment *)other;
		
		if ( equipment->getTypeName() != key )
			return;
	}
	else if ( key.length() )
	{
		if ( !other->isSubclassOf( Sentient ) || !( ( (Sentient *)other )->HasItem( key.c_str() ) ) )
		{
			Item        *item;
			ClassDef		*cls;
			
			cls = getClass( key.c_str() );
			if ( !cls )
			{
				gi.WDPrintf( "No item named '%s'\n", key.c_str() );
				return;
			}
			item = ( Item * )cls->newInstance();
			item->CancelEventsOfType( EV_Item_DropToFloor );
			item->CancelEventsOfType( EV_Remove );
			item->ProcessPendingEvents();
			gi.centerprintf ( other->edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$ItemNeeded$$%s", item->getName().c_str() );
			delete item;
			return;
		}
		else if ( other->isSubclassOf( Sentient ) )
		{
			Item *item = ( (Sentient *)other )->FindItem( key.c_str() );
			
			if ( !item )
				return;

			if ( item->isSubclassOf( Equipment ) )
			{
				if ( _nextNeedToUseTime < level.time )
				{
					gi.centerprintf ( other->edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$NeedToUse$$ %s", key.c_str() );

					if ( other->isSubclassOf( Player ) )
					{
						Player *player = (Player *)other;

						player->loadUseItem( key );
					}

					_nextNeedToUseTime = level.time + 1.0f;
				}

				return;
			}
		}
	}
	
	if ( uselabel.length() )
	{
		//ScriptVariableList *vars;
		
		// since we use a SafePtr, the thread pointer will be NULL if the thread has ended
		// so we should just clear our label and continue
		if ( !usethread )
		{
			uselabel = "";
			return;
		}
		
		setActivatingEntity( other );
		
		e = new Event( EV_ScriptThread_Callback );
		e->AddEntity( this );
		e->AddString( uselabel );
		e->AddEntity( other );
		
		/* vars = usethread->Vars();
		vars->SetVariable( "other", other );
		if ( key.length() )
		{
		vars->SetVariable( "key", key.c_str() );
	} */
		usethread->ProcessEvent( e );
	}
}

void ScriptSlave::OnDamage( Event *ev )
{
	const char *jumpto;
	
	damagelabel = "";
	
	jumpto = ev->GetString( 1 );
	damagethread = ev->GetThread();
	
	assert( jumpto && damagethread );
	
	if ( damagethread && !damagethread->labelExists( jumpto ) )
	{
		ev->Error( "Label '%s' not found", jumpto );
		return;
	}
	
	damagelabel = jumpto;
}

void ScriptSlave::NoDamage( Event * )
{
	damagelabel = "";
}

void ScriptSlave::DamageFunc( Event *ev )
{
	Event			*e;
	//Entity		*inflictor;
	Entity		*attacker;
	//int			damage;
	//Vector		position;
	//Vector		direction;
	//ScriptVariableList *vars;
	
	attacker	= ev->GetEntity( 3 );

	if ( !_canBeAttackedByOtherScriptSlaves )
		{
		if ( attacker->isSubclassOf(ScriptSlave) )
			return;
		}

	if ( _handlesDamage )
	{
		Event *newDamageEvent = new Event (ev);
		Entity::DamageEvent(newDamageEvent);
	}
	
	if ( damagelabel.length() )
	{
		// since we use a SafePtr, the thread pointer will be NULL if the thread has ended
		// so we should just clear our label and continue
		if ( !damagethread )
		{
			damagelabel = "";
			return;
		}
		
		if( _requiredMODlist.NumObjects() != 0 )
		{
			bool modMatches = false;
			for( int i = 1;	!modMatches && i <= _requiredMODlist.NumObjects(); i++ )
			{
				str& modname = _requiredMODlist.ObjectAt( i );
				int modID = MOD_NameToNum( modname );
				int damageMOD = ev->GetInteger( 9 );

				if ( modID == damageMOD )
					modMatches = true;
			}

			if( !modMatches )
				return;
		}
		
		
		setActivatingEntity( attacker );
		
		e = new Event( EV_ScriptThread_Callback );
		e->AddEntity( this );
		e->AddString( damagelabel );
		e->AddEntity( attacker );
		
		/* damage		= ev->GetInteger( 1 );
		inflictor	= ev->GetEntity( 2 );
		position		= ev->GetVector( 4 );
		direction	= ev->GetVector( 5 ); */
		
		/* vars = damagethread->Vars();
		vars->SetVariable( "damage", damage );
		vars->SetVariable( "inflictor", inflictor );
		vars->SetVariable( "attacker", attacker );
		vars->SetVariable( "position", position );
		vars->SetVariable( "direction", direction ); */
		damagethread->ProcessEvent( e );
	}
	
	if ( _bloodModel.length() )
	{
		SpawnEffect( _bloodModel , ev->GetVector( 4 ) , ev->GetVector( 6 ) , 1.0f );
	}

	if ( _damageEffect.length() )
	{
		//SpawnEffect( "models/fx/fx-impactburn-sniperrifle.tik", ev->GetVector( 4 ), ev->GetVector( 6 ), 1.0f );
		SpawnEffect( "models/fx/fx-electricitymesh-impactpoint.tik", ev->GetVector( 4 ), ev->GetVector( 6 ), 1.0f );
	}
}

void ScriptSlave::SetDamage( Event *ev )
{
	dmg = ev->GetFloat( 1 );
}

void ScriptSlave::SetMeansOfDeath( Event *ev )
{
	dmg_means_of_death = MOD_NameToNum( ev->GetString( 1 ) );
}

void ScriptSlave::CreatePath( SplinePath *path, splinetype_t type )
{
	SplinePath* node;
	SplinePath* nextNode;
	
	if ( !splinePath )
	{
		splinePath = new BSpline;
	}
	
	splinePath->Clear();
	splinePath->SetType( type );
	
	node = path;
	while( node != NULL )
	{
		splinePath->AppendControlPoint( node->origin, node->angles, node->speed );
		
		// get the next node and check it before using it
		nextNode = node->GetNext();
		if( nextNode == node )
		{
			gi.Error( ERR_DROP, "info_splinepath '%s' targets itself\n", node->targetname.c_str() );
		}
		
		// don't loop
		if ( nextNode == path )
		{
			break;
		}

		// move to the next node
		node = nextNode;
	}
}

void ScriptSlave::FollowPath( Event *ev )
{
	int i, argnum;
	Entity * ent;
	const char * token;
	SplinePath *path;
	qboolean clamp;
	float starttime;
	
	
	ent = ev->GetEntity( 1 );
	argnum = 2;
	starttime = -2;
	clamp = true;
	ignoreangles = false;
	splineangles = true;
	for ( i = argnum; i <= ev->NumArgs() ; i++ )
	{
		token = ev->GetString( i );
		if (!strcmpi( token, "ignoreangles"))
		{
			ignoreangles = true;
		}
		else if (!strcmpi( token, "normalangles"))
		{
			splineangles = false;
		}
		else if (!strcmpi (token, "loop"))
		{
			clamp = false;
		}
		else if ( IsNumeric( token ) )
		{
			starttime = Q_atof( token );
		}
		else
		{
			ev->Error( "Unknown followpath command %s.", token );
		}
	}
	if ( ent && ent->isSubclassOf( SplinePath ) )
	{
		commandswaiting = true;
		path = ( SplinePath * )ent;
		if ( clamp )
			CreatePath( path, SPLINE_CLAMP );
		else
			CreatePath( path, SPLINE_LOOP );
		
		currentNode = path;
		
		if ( currentNode->thread != "" )
		{
			if ( !ExecuteThread( currentNode->thread , true , this) )
			{
				gi.Error( ERR_DROP, "Scriptslave could not start thread '%s' from info_splinepath '%s'\n", 
					currentNode->thread.c_str(), currentNode->targetname.c_str() );
			}
		}
		
		if ( currentNode->triggertarget != "" )
		{
			Entity	*ent;
			Event		*event;
			
			ent = NULL;
			do
			{
				ent = G_FindTarget( ent, currentNode->triggertarget.c_str() );
				if ( !ent )
				{
					break;
				}
				event = new Event( EV_Activate );
				event->AddEntity( this );
				ent->PostEvent( event, 0.0f );
			}
			while ( 1 );
		}
		
		splineTime = starttime;
		lastTime = (int)(splineTime + 2.0f);
		newTime = (int)(splineTime + 2.0f);
		CancelEventsOfType( EV_ScriptSlave_FollowingPath );
		if ( !ignoreangles )
		{
			avelocity = vec_zero;
		}
		velocity = vec_zero;
	}
}

void ScriptSlave::EndPath( Event * )
{
	if ( !splinePath )
		return;
	
	delete splinePath;
	splinePath = NULL;
	velocity = vec_zero;
	if ( !ignoreangles )
	{
		avelocity = vec_zero;
	}
}

void ScriptSlave::FollowingPath( Event * )
{
	Vector	pos;
	Vector	orient;
	float    speed_multiplier;
	
	if ( !splinePath )
		return;
	
	if ( !thinking )
	   {
		velocity = vec_zero;
		if ( !ignoreangles )
		{
			avelocity = vec_zero;
		}
		
		return;
		//PostEvent( EV_ScriptSlave_FollowingPath, level.frametime );
	}
	
	if ( ( splinePath->GetType() == SPLINE_CLAMP ) && ( splineTime > ( splinePath->EndPoint() - 2.0f ) ) )
	{
		delete splinePath;
		splinePath = NULL;
		velocity = vec_zero;
		if ( !ignoreangles )
		{
			avelocity = vec_zero;
		}
		moving = false;
		ProcessEvent( EV_ScriptSlave_MoveDone );
		return;
	}
	
	if ( ( lastTime != newTime ) && currentNode )
	{
		if ( newTime > 1 )
		{
			
			if ( currentNode->thread != "" )
			{
				if ( !ExecuteThread( currentNode->thread ,true , this) )
				{
					gi.Error( ERR_DROP, "Scriptslave could not start thread '%s' from info_splinepath '%s'\n", 
						currentNode->thread.c_str(), currentNode->targetname.c_str() );
				}
			}
			
			if ( currentNode->triggertarget != "" )
			{
				Entity	*ent;
				Event		*event;
				
				ent = NULL;
				do
				{
					ent = G_FindTarget( ent, currentNode->triggertarget.c_str() );
					if ( !ent )
					{
						break;
					}
					event = new Event( EV_Activate );
					event->AddEntity( this );
					ent->PostEvent( event, 0.0f );
				}
				while ( 1 );
			}
			
		}
		
		currentNode = currentNode->GetNext();
	}
	
	lastTime = newTime;
	
	speed_multiplier = splinePath->Eval( splineTime, pos, orient );
	
	splineTime += level.frametime * speed_multiplier;
	
	velocity = ( pos - origin ) * ( 1.0f / level.frametime );
	if ( !ignoreangles )
	{
		if ( splineangles )
		{
			avelocity = ( orient - angles ) * ( 1.0f / level.frametime );
		}
		else
		{
			float len;
			
			len = velocity.length();
			if ( len > 0.05f )
            {
				Vector ang;
				Vector dir;
				float  aroll;
				
				aroll = avelocity[ ROLL ];
				dir = velocity * ( 1.0f / len );
				ang = dir.toAngles();
				avelocity = ( ang - angles ) * ( 1.0f / level.frametime );
				avelocity[ ROLL ] = aroll;
            }
			else
				avelocity = vec_zero;
		}
	}
	
	newTime = splineTime + 2.0f;
	
	if ( newTime < 0 )
	{
		newTime = 0;
	}
	
	PostEvent( EV_ScriptSlave_FollowingPath, level.frametime );	
	
}

void ScriptSlave::Explode( Event *ev )
{
	float damage;
	
	if ( ev->NumArgs() )
	{
		damage = ev->GetFloat( 1 );
	}
	else
	{
		damage = 120.0f;
	}
	
	CreateExplosion( origin, damage, this, this, this );
}

void ScriptSlave::NotShootable( Event * )
{
	setContents( 0 );
}

void ScriptSlave::OpenPortal( Event * )
{
	if ( !_portalOpen )
	{
 		gi.AdjustAreaPortalState( this->edict, true );
		_portalOpen = true;
	}
}

void ScriptSlave::ClosePortal( Event * )
{
	if ( _portalOpen )
	{
		gi.AdjustAreaPortalState( this->edict, false );
		_portalOpen = false;
	}
}

void ScriptSlave::PhysicsOn( Event * )
{
	commandswaiting = false;
	setMoveType( MOVETYPE_BOUNCE );
	setSolidType( SOLID_BBOX );
	velocity = Vector(0, 0, 1);
	edict->clipmask = MASK_SOLID|CONTENTS_BODY;
}

void ScriptSlave::PhysicsOff( Event * )
{
	Event * event;
	
	commandswaiting = false;
	setMoveType( MOVETYPE_PUSH );
	edict->clipmask = 0;
	// become solid again
	event = new Event( EV_Model );
	event->AddString( model );
	PostEvent( event, 0.0f );
}

void ScriptSlave::PhysicsVelocity( Event *ev )
{
	velocity += ev->GetVector( 1 );
}

void ScriptSlave::StopEvent( Event * )
{
	Stop();
}

void ScriptSlave::Stop( void )
{
	thinking = false;
}

void ScriptSlave::ContinueEvent( Event * )
{
	Continue();
}

void ScriptSlave::Continue( void )
{
	thinking = true;
	PostEvent( EV_ScriptSlave_FollowingPath, level.frametime );
}

//-----------------------------------------------------
//
// Name:		Think
// Class:		ScriptSlave
//
// Description:	Processes the updates for the Script Slave.
//
// Parameters:	None
//
// Returns:		None
//-----------------------------------------------------
void ScriptSlave::Think()
{
	if(flags & FL_TOUCH_TRIGGERS)
	{
		G_TouchTriggers(this);
	}
}

/*****************************************************************************/
/*QUAKED script_model (0 0.5 1) (0 0 0) (0 0 0) NOT_SOLID LIT_STATIC

******************************************************************************/

Event EV_ScriptModel_SetAnim
(
	"anim",
	EV_DEFAULT,
	"s",
	"anim_name",
	"Sets the script model's animation"
);
Event EV_ScriptModel_SetAnimDriven
(
	"animdriven",
	EV_DEFAULT,
	"B",
	"boolean",
	"Sets the script model to be anim driven"
);
Event EV_ScriptModel_AnimOnce
(
	"animonce",
	EV_SCRIPTONLY,
	"s",
	"anim_name",
	"Sets the script model's animation but only plays it once"
);

CLASS_DECLARATION( ScriptSlave, ScriptModel, "script_model" )
{
	{ &EV_Gib,							&ScriptModel::GibEvent },
	{ &EV_SetAngle,						&ScriptModel::SetAngleEvent },
	{ &EV_ScriptModel_SetAnim,			&ScriptModel::SetAnimEvent },
	{ &EV_ScriptModel_SetAnimDriven,	&ScriptModel::SetAnimDrivenEvent },
	{ &EV_ScriptModel_AnimOnce,			&ScriptModel::AnimOnceEvent },
	{ &EV_Model,						&ScriptModel::SetModelEvent },

	{ NULL, NULL },
};

ScriptModel::ScriptModel()
{
	// this is a tiki model
	edict->s.eType = ET_MODELANIM;
	animationDriven = false;
	
	animate = new Animate( this );
}

void ScriptModel::Think( void )
{
	total_delta = vec_zero;
	ScriptSlave::Think();
	
	if(animationDriven)
	{
		localangles = InterceptTargetXY( GetNewPosition(), Vector::Identity(), velocity.lengthXY() );
		SetNewAngles( localangles );
		setAngles( localangles );
		
		// Set velocity based on current delta move
		Vector forward;
		Vector left;
		Vector up;
		localangles.AngleVectors( &forward, &left, &up );
		
		total_delta /= level.frametime;
		velocity = ( forward * total_delta[0] ) + ( left * total_delta[1] ) + ( up * total_delta[2] );
	}
}

void ScriptModel::SetModelEvent( Event *ev )
{
	char	 modelname[256] ;
	char	*tmpPtr ;
	
	Q_strncpyz( modelname, ev->GetString( 1 ), sizeof( modelname ) );
	tmpPtr = strstr(modelname, "*");
	
	if (tmpPtr)
	{
		ev->SetString( 1 , tmpPtr );
	}
	
	ScriptSlave::SetModelEvent( ev );
	setSolidType( SOLID_BBOX );
	
	if ( ( gi.IsModel( edict->s.modelindex ) ) && !mins.length() && !maxs.length() )
	{
		gi.CalculateBounds( edict->s.modelindex, edict->s.scale, mins, maxs );
	}
}

void ScriptModel::SetAnimEvent( Event *ev )
{
	const char * const animname = ev->GetString( 1 );
	if ( animname && strlen( animname ) && gi.IsModel( edict->s.modelindex ) )
	{
		int animnum = gi.Anim_NumForName( edict->s.modelindex, animname );
		
		if ( animnum >= 0 )
		{
			animate->NewAnim( animnum );
		}
	}
}

void ScriptModel::SetAnimDrivenEvent( Event *ev )
{
	if ( (ev->NumArgs() > 0) && ( ev->GetBoolean( 1 ) == false ) )
	{
		animationDriven = false;
	}
	else
	{
		animationDriven = true;
		turnThinkOn();
	}
}

void ScriptModel::AnimOnceEvent( Event *ev )
{
	const char * animname;
	
	animname = ev->GetString( 1 );
	if ( animname && strlen( animname ) && gi.IsModel( edict->s.modelindex ) )
	{
		animate->RandomAnimate( animname, EV_StopAnimating );
	}
}

void ScriptModel::SetAngleEvent( Event *ev )
{
	float angle;
	
	angle = ev->GetFloat( 1 );
	if ( angle == -1.0f )
	{
		ForwardDir = Vector( 0.0f, 0.0f, 90.0f );
		localangles = Vector( -90.0f, 0.0f, 0.0f );
	}
	else if ( angle == -2.0f )
	{
		ForwardDir = Vector( 0.0f, 0.0f, -90.0f );
		localangles = Vector( 90.0f, 0.0f, 0.0f );
	}
	else
	{
		ForwardDir = Vector( 0.0f, angle, 0.0f );
		localangles = Vector( 0.0f, angle, 0.0f );
	}
	
	setAngles( localangles );
}

void ScriptModel::GibEvent( Event *ev )
{
	int      num,power;
	float    scale;
	
	setSolidType( SOLID_NOT );
	hideModel();
	
	if ( !com_blood->integer )
	{
		PostEvent( EV_Remove, 0.0f );
		return;
	}
	
	num = ev->GetInteger( 1 );
	power = ev->GetInteger( 2 );
	scale = ev->GetFloat( 3 );
	
	power = -power;
	
	if ( ev->NumArgs() > 3 )
	{
		CreateGibs( this, power, scale, num, ev->GetString( 4 ) );
	}
	else
	{
		CreateGibs( this, power, scale, num );
	}
	
	PostEvent( EV_Remove, 0.0f );
}

/*****************************************************************************/
/*QUAKED script_origin (1.0 0 0) (-8 -8 -8) (8 8 8)

Used as an alternate origin for objects.  Bind the object to the script_origin
in order to simulate changing that object's origin.
******************************************************************************/

CLASS_DECLARATION( ScriptSlave, ScriptOrigin, "script_origin" )
{
	{ &EV_Model,				&ScriptOrigin::SetModelEvent },

	{ NULL, NULL }
};

ScriptOrigin::ScriptOrigin()
{
	setContents( 0 );
	setSolidType( SOLID_NOT );
}

/*****************************************************************************/
/*QUAKED script_skyorigin (1.0 0 0) ?

Used to specify the origin of a portal sky
******************************************************************************/

Event EV_ScriptSkyOrigin_SetBasePosition
(
	"baseposition",
	EV_SCRIPTONLY,
	"v",
	"base_position",
	"Sets the base position of the sky origin."
);
Event EV_ScriptSkyOrigin_SetPlayerBasePosition
(
	"playerbaseposition",
	EV_SCRIPTONLY,
	"v",
	"base_position",
	"Sets the base position for the player for the sky origin."
);
Event EV_ScriptSkyOrigin_SetTranslationMultiplier
(
	"translationmult",
	EV_SCRIPTONLY,
	"f",
	"translation_multiplier",
	"Sets the translation multiplier for the sky origin."
);
Event EV_ScriptSkyOrigin_SetMaxDistance
(
	"maxtranslationdist",
	EV_SCRIPTONLY,
	"f",
	"max_translation_distance",
	"Sets the maximum distance the sky origin will translate."
);

CLASS_DECLARATION( ScriptSlave, ScriptSkyOrigin, "script_skyorigin" )
{
	{ &EV_ScriptSkyOrigin_SetBasePosition,					&ScriptSkyOrigin::SetBasePosition },
	{ &EV_ScriptSkyOrigin_SetPlayerBasePosition,			&ScriptSkyOrigin::SetPlayerBasePosition },
	{ &EV_ScriptSkyOrigin_SetTranslationMultiplier,			&ScriptSkyOrigin::SetTranslationMultiplier },
	{ &EV_ScriptSkyOrigin_SetMaxDistance,					&ScriptSkyOrigin::SetMaxDistance },

	{ NULL, NULL }
};

ScriptSkyOrigin::ScriptSkyOrigin()
{
	edict->s.renderfx |= RF_SKYORIGIN;
	setContents( 0 );
	setSolidType( SOLID_NOT );
	turnThinkOn();
	
	use_base_position = false;
	use_player_base_position = false;
	translation_multiplier = 0;
	max_distance = 0;
}

void ScriptSkyOrigin::Think( void )
{
	Vector delta;
	Entity *player;
	Vector new_origin;
	
	new_origin = origin;
	
	if ( use_base_position )
	{
		if ( translation_multiplier  )
		{
			// Get player
			
			player = g_entities[ 0 ].entity;
			
			if ( !use_player_base_position )
			{
				// Get current player position
				
				player_base_position = player->origin;
				
				use_player_base_position = true;
			}
			
			// Calculate the new origin
			
			delta = player->origin - player_base_position;
			delta *= translation_multiplier;
			
			if ( max_distance && ( delta.length() > max_distance ) )
			{
				delta.normalize();
				delta *= max_distance;
			}
			
			new_origin = base_position + delta;
		}
		else
		{
			new_origin = base_position;
		}
	}
	
	setOrigin( new_origin );
}

void ScriptSkyOrigin::SetBasePosition( Event *ev )
{
	use_base_position = true;
	base_position = ev->GetVector( 1 );
	use_player_base_position = false;
}

void ScriptSkyOrigin::SetPlayerBasePosition( Event *ev )
{
	use_player_base_position = true;
	player_base_position = ev->GetVector( 1 );
}

void ScriptSkyOrigin::SetTranslationMultiplier( Event *ev )
{
	translation_multiplier = ev->GetFloat( 1 );
}

void ScriptSkyOrigin::SetMaxDistance( Event *ev )
{
	max_distance = ev->GetFloat( 1 );
}


//1ST PLAYABLE HACK STUFF
void ScriptSlave::Hack_AddParms( Event *ev )
{
	_forcefieldNumber = ev->GetFloat( 1 );
	_triggerNumber   = ev->GetFloat( 2 );   
}

void ScriptSlave::Hack_GetForceFieldNumber( Event *ev )
{
	ev->ReturnFloat( _forcefieldNumber );
}

void ScriptSlave::Hack_GetScanner( Event *ev )
{
	ev->ReturnEntity( _scanner );   
}

void ScriptSlave::Hack_GetTriggerNumber( Event *ev )
{
	ev->ReturnFloat( _triggerNumber );       
}

void ScriptSlave::HandlesDamage( Event *ev )
{
	_handlesDamage = ev->GetBoolean( 1 );
}

void ScriptSlave::setDamageEffect( Event *ev )
{
	_damageEffect = ev->GetString( 1 );
}

void ScriptSlave::setBloodModel( Event *ev )
{
	_bloodModel = ev->GetString( 1 );	
}

void ScriptSlave::addRequiredDamageMOD( Event *ev )
{
	str modname( ev->GetString( 1 ) );
	assert( modname.length() > 0 );
	_requiredMODlist.AddObject( modname );

}

void ScriptSlave::setCanBeAttackedByOtherSlaves(Event *ev)
{
	_canBeAttackedByOtherScriptSlaves = ev->GetBoolean( 1 );
}
