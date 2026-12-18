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

////////////////////////////////////////////////////////////////////////////////////////
// RAVEN SOFTWARE - STAR WARS: JK II
//  (c) 2002 Activision

////////////////////////////////////////////////////////////////////////////////////////
// Includes
////////////////////////////////////////////////////////////////////////////////////////
#include "sim/b_local.h"
#include "sim/g_game_hooks.h"
#include "core/vec3.h"

#include <array>
#include <utility>
#include <vector>

namespace
{
inline Vec3 HTVec3( const vec3_t v )
{
	return Vec3{ v[0], v[1], v[2] };
}
} // namespace


////////////////////////////////////////////////////////////////////////////////////////
// Defines
////////////////////////////////////////////////////////////////////////////////////////
#define		MAX_TROOPS				100
#define		MAX_ENTS_PER_TROOP		7
#define		MAX_TROOP_JOIN_DIST2	1000000  //1000 units
#define		MAX_TROOP_MERGE_DIST2	250000   //500 units
#define		TARGET_POS_VISITED		10000    //100 units


bool NPC_IsTrooper(gentity_t* actor);

enum
{
	SPEECH_CHASE,
	SPEECH_CONFUSED,
	SPEECH_COVER,
	SPEECH_DETECTED,
	SPEECH_GIVEUP,
	SPEECH_LOOK,
	SPEECH_LOST,
	SPEECH_OUTFLANK,
	SPEECH_ESCAPING,
	SPEECH_SIGHT,
	SPEECH_SOUND,
	SPEECH_SUSPICIOUS,
	SPEECH_YELL,
	SPEECH_PUSHED
};
extern void G_AddVoiceEvent( gentity_t *self, int event, int speakDebounceTime );
extern void CG_DrawEdge( vec3_t start, vec3_t end, int type );
static void HT_Speech( gentity_t *self, int speechType, float failChance )
{
	if ( Q_flrand(0.0f, 1.0f) < failChance )
	{
		return;
	}

	if ( failChance >= 0 )
	{//a negative failChance makes it always talk
		if ( self->NPC->group )
		{//group AI speech debounce timer
			if ( self->NPC->group->speechDebounceTime > level.time )
			{
				return;
			}
			/*
			else if ( !self->NPC->group->enemy )
			{
				if ( groupSpeechDebounceTime[self->client->playerTeam] > level.time )
				{
					return;
				}
			}
			*/
		}
		else if ( !TIMER_Done( self, "chatter" ) )
		{//personal timer
			return;
		}
	}

	TIMER_Set( self, "chatter", DF3_MsToUs( Q_irand( 2000, 4000 ) ) );

	if ( self->NPC->blockedSpeechDebounceTime > level.time )
	{
		return;
	}

	switch( speechType )
	{
	case SPEECH_CHASE:
		G_AddVoiceEvent( self, Q_irand(EV_CHASE1, EV_CHASE3), 2000 );
		break;
	case SPEECH_CONFUSED:
		G_AddVoiceEvent( self, Q_irand(EV_CONFUSE1, EV_CONFUSE3), 2000 );
		break;
	case SPEECH_COVER:
		G_AddVoiceEvent( self, Q_irand(EV_COVER1, EV_COVER5), 2000 );
		break;
	case SPEECH_DETECTED:
		G_AddVoiceEvent( self, Q_irand(EV_DETECTED1, EV_DETECTED5), 2000 );
		break;
	case SPEECH_GIVEUP:
		G_AddVoiceEvent( self, Q_irand(EV_GIVEUP1, EV_GIVEUP4), 2000 );
		break;
	case SPEECH_LOOK:
		G_AddVoiceEvent( self, Q_irand(EV_LOOK1, EV_LOOK2), 2000 );
		break;
	case SPEECH_LOST:
		G_AddVoiceEvent( self, EV_LOST1, 2000 );
		break;
	case SPEECH_OUTFLANK:
		G_AddVoiceEvent( self, Q_irand(EV_OUTFLANK1, EV_OUTFLANK2), 2000 );
		break;
	case SPEECH_ESCAPING:
		G_AddVoiceEvent( self, Q_irand(EV_ESCAPING1, EV_ESCAPING3), 2000 );
		break;
	case SPEECH_SIGHT:
		G_AddVoiceEvent( self, Q_irand(EV_SIGHT1, EV_SIGHT3), 2000 );
		break;
	case SPEECH_SOUND:
		G_AddVoiceEvent( self, Q_irand(EV_SOUND1, EV_SOUND3), 2000 );
		break;
	case SPEECH_SUSPICIOUS:
		G_AddVoiceEvent( self, Q_irand(EV_SUSPICIOUS1, EV_SUSPICIOUS5), 2000 );
		break;
	case SPEECH_YELL:
		G_AddVoiceEvent( self, Q_irand( EV_ANGER1, EV_ANGER3 ), 2000 );
		break;
	case SPEECH_PUSHED:
		G_AddVoiceEvent( self, Q_irand( EV_PUSHED1, EV_PUSHED3 ), 2000 );
		break;
	default:
		break;
	}

	self->NPC->blockedSpeechDebounceTime = level.time + DF3_MsToUs( 2000 );
}




////////////////////////////////////////////////////////////////////////////////////////
// The Troop
class	CTroop
{
	////////////////////////////////////////////////////////////////////////////////////
	// Various Troop Wide Data
	////////////////////////////////////////////////////////////////////////////////////
	int				mTroopHandle;
	int				mTroopTeam;
	bool			mTroopReform;

	float			mFormSpacingFwd;
	float			mFormSpacingRight;

public:
	bool	Empty()					{return mActors.empty();}
	int		Team()					{return mTroopTeam;}
	int		Handle()				{return mTroopHandle;}

	////////////////////////////////////////////////////////////////////////////////////
	// Initialize - Clear out all data, all actors, reset all variables
	////////////////////////////////////////////////////////////////////////////////////
	void	Initialize(int TroopHandle=0)
	{
		mActors.clear();
		mTarget			= nullptr;
		mState			= TS_NONE;
		mTroopHandle	= TroopHandle;
		mTroopTeam		= 0;
		mTroopReform	= false;
	}
	////////////////////////////////////////////////////////////////////////////////////
	// DistanceSq - Quick Operation to see how far an ent is from the rest of the troop
	////////////////////////////////////////////////////////////////////////////////////
	float	DistanceSq(gentity_t* ent)
	{
		if (mActors.size())
		{
			return DistanceSquared(ent->currentOrigin, mActors[0]->currentOrigin);
		}
		return 0.0f;
	}










private:
	////////////////////////////////////////////////////////////////////////////////////
	// The Actors
	//
	// Actors are all the troopers who belong to the group, their positions in this
	// vector affect their positions in the troop, whith the first actor as the leader
	////////////////////////////////////////////////////////////////////////////////////
	std::vector<gentity_t*>	mActors;

	////////////////////////////////////////////////////////////////////////////////////
	// MakeActorLeader - Move A Given Index To A Leader Position
	////////////////////////////////////////////////////////////////////////////////////
	void		MakeActorLeader(int index)
	{
		if (index!=0)
		{
			mActors[0]->client->leader = nullptr;
			std::swap(mActors[index], mActors[0]);
		}
		mActors[0]->client->leader = mActors[0];
		if (mActors[0])
		{
			if (mActors[0]->client->NPC_class==CLASS_HAZARD_TROOPER)
			{
				mFormSpacingFwd		= 75.0f;
				mFormSpacingRight	= 50.0f;
			}
			else
			{
				mFormSpacingFwd		= 75.0f;
				mFormSpacingRight	= 20.0f;
			}
		}
	}

public:
	////////////////////////////////////////////////////////////////////////////////////
	// AddActor - Adds a new actor to the troop & automatically promote to leader
	////////////////////////////////////////////////////////////////////////////////////
	void	AddActor(gentity_t* actor)
	{
		if (!actor || !actor->NPC || actor->NPC->troop != 0 || mActors.size() >= MAX_ENTS_PER_TROOP)
		{
			assert(!"CTroop::AddActor: actor already in troop or troop full");
			return;
		}
		actor->NPC->troop = mTroopHandle;
		mActors.push_back(actor);
		mTroopReform = true;
		if ((mActors.size()==1) || (actor->NPC->rank > mActors[0]->NPC->rank))
		{
			MakeActorLeader(static_cast<int>(mActors.size())-1);
		}
		if (!mTroopTeam)
		{
			mTroopTeam = actor->client->playerTeam;
		}
	}

	////////////////////////////////////////////////////////////////////////////////////
	// RemoveActor - Removes an actor from the troop & automatically promote leader
	////////////////////////////////////////////////////////////////////////////////////
	void	RemoveActor(gentity_t* actor)
	{
		assert(actor->NPC->troop==mTroopHandle);
		int		bestNewLeader=-1;
		int		numEnts = static_cast<int>(mActors.size());
		//bool	found = false;
		mTroopReform = true;

		// Find The Actor
		//----------------
		for (int i=0; i<numEnts; i++)
		{
			if (mActors[i]==actor)
			{
				//found = true;
				mActors[i] = mActors.back();
				mActors.pop_back();
				numEnts --;
				if (i==0 && !mActors.empty())
				{
					bestNewLeader = 0;
				}
			}

			if (i<numEnts && bestNewLeader>=0 && (mActors[i]->NPC->rank > mActors[bestNewLeader]->NPC->rank))
			{
				bestNewLeader = i;
			}
		}
		if (!mActors.empty() && bestNewLeader>=0)
		{
			MakeActorLeader(bestNewLeader);
		}

		//assert(found);
		actor->NPC->troop = 0;
	}

private:
	////////////////////////////////////////////////////////////////////////////////////
	// Enemy
	//
	// The troop has a collective enemy that it knows about, which is updated by all
	// the members of the group;
	////////////////////////////////////////////////////////////////////////////////////
	gentity_t*		mTarget;
	bool			mTargetVisable;
	int64_t		mTargetVisableStartTime;
	int64_t		mTargetVisableStopTime;
	Vec3			mTargetVisablePosition{};
	int				mTargetIndex;
	int64_t		mTargetLastKnownTime;
	Vec3			mTargetLastKnownPosition{};
	bool			mTargetLastKnownPositionVisited;

	////////////////////////////////////////////////////////////////////////////////////
	// RegisterTarget - Records That the target is seen, when and where
	////////////////////////////////////////////////////////////////////////////////////
	void			RegisterTarget(gentity_t* target, int index, bool visable)
	{
		if (!mTarget)
		{
			HT_Speech(mActors[0], SPEECH_DETECTED, 0);
		}
		else if ((level.time - mTargetLastKnownTime)>DF3_MsToUs( 8000 ))
		{
			HT_Speech(mActors[0], SPEECH_SIGHT, 0);
		}

		if (visable)
		{
			mTargetVisableStopTime = level.time;
			if (!mTargetVisable)
			{
				mTargetVisableStartTime = level.time;
			}

 			CalcEntitySpot(target, SPOT_HEAD, mTargetVisablePosition.data());
			mTargetVisablePosition[2] -= 10.0f;
		}

		mTarget							= target;
		mTargetVisable					= visable;
		mTargetIndex					= index;
		mTargetLastKnownTime			= level.time;
		mTargetLastKnownPosition		= HTVec3(target->currentOrigin);
		mTargetLastKnownPositionVisited = false;
	}

	////////////////////////////////////////////////////////////////////////////////////
	// RegisterTarget - Records That the target is seen, when and where
	////////////////////////////////////////////////////////////////////////////////////
	bool			TargetLastKnownPositionVisited()
	{
		if (!mTargetLastKnownPositionVisited)
		{
			float dist = DistanceSquared(mTargetLastKnownPosition.data(), mActors[0]->currentOrigin);
			mTargetLastKnownPositionVisited = (dist<TARGET_POS_VISITED);
		}
		return mTargetLastKnownPositionVisited;
	}

	float			ClampScale(float val)
	{
		if (val>1.0f)
		{
			val = 1.0f;
		}
		if (val<0.0f)
		{
			val = 0.0f;
		}
		return val;
	}

	////////////////////////////////////////////////////////////////////////////////////
	// Target Visibility
	//
	// Compute all factors that can add visibility to a target
	////////////////////////////////////////////////////////////////////////////////////
	float			TargetVisibility(gentity_t*	target)
	{
		float	Scale = 0.8f;
		if (target->client && target->client->ps.weapon==WP_SABER && target->client->ps.SaberActive())
		{
			Scale += 0.1f;
		}
		return ClampScale(Scale);
	}

	////////////////////////////////////////////////////////////////////////////////////
	//
	////////////////////////////////////////////////////////////////////////////////////
	float			TargetNoiseLevel(gentity_t*	target)
	{
		float	Scale = 0.1f;
		Scale	+= target->resultspeed / (float)g_speed->integer;
		if (target->client && target->client->ps.weapon==WP_SABER && target->client->ps.SaberActive())
		{
			Scale += 0.2f;
		}
		return ClampScale(Scale);
	}

	////////////////////////////////////////////////////////////////////////////////////
	// Scan For Enemies
	////////////////////////////////////////////////////////////////////////////////////
	void			ScanForTarget(int scannerIndex)
	{
		gentity_t*		target;
		int				targetIndex=0;
		int				targetStop=ENTITYNUM_WORLD;
		Vec3			targetPos{};
		Vec3			targetDirection{};
		float			targetDistance;
		float			targetVisibility;
		float			targetNoiseLevel;

		gentity_t*		scanner					= mActors[scannerIndex];
		gNPCstats_t*	scannerStats			= &(scanner->NPC->stats);
		float			scannerMaxViewDist		= scannerStats->visrange;
		float			scannerMinVisability	= 0.1f;//1.0f - scannerStats->vigilance;
		float			scannerMaxHearDist		= scannerStats->earshot;
		float			scannerMinNoiseLevel	= 0.3f;//1.0f - scannerStats->vigilance;
		Vec3			scannerPos				= HTVec3(scanner->currentOrigin);
		Vec3			scannerFwd{};
		AngleVectors(scanner->currentAngles, scannerFwd.data(), nullptr, nullptr);

		// If Existing Target, Only Check It
		//-----------------------------------
		if (mTarget)
		{
			targetIndex		= mTargetIndex;
			targetStop		= mTargetIndex+1;
		}

		SaveNPCGlobals();
		SetNPCGlobals(scanner);


		for (; targetIndex<targetStop; targetIndex++)
		{
			target				= &g_entities[targetIndex];
			if (!NPC_ValidEnemy(target))
			{
				continue;
			}

			targetPos			= HTVec3(target->currentOrigin);
			if (target->client && target->client->ps.leanofs)
			{
				targetPos		= HTVec3(target->client->renderInfo.eyePoint);
			}

			targetDirection		= (targetPos - scannerPos);
			targetDistance		= VectorNormalize(targetDirection.data());

			// Can The Scanner SEE The Target?
			//---------------------------------
			if (targetDistance<scannerMaxViewDist)
			{
				targetVisibility	= TargetVisibility(target);
				targetVisibility	*= Dot(targetDirection, scannerFwd);
				if (targetVisibility>scannerMinVisability)
				{
					if (NPC_ClearLOS(targetPos.data()))
					{
						RegisterTarget(target, targetIndex, true);
						RestoreNPCGlobals();
						return;
					}
				}
			}

			// Can The Scanner HEAR The Target?
			//----------------------------------
			if (targetDistance<scannerMaxHearDist)
			{
				targetNoiseLevel = TargetNoiseLevel(target);
				targetNoiseLevel *= (1.0f - (targetDistance/scannerMaxHearDist));	// scale by distance
				if (targetNoiseLevel>scannerMinNoiseLevel)
				{
					RegisterTarget(target, targetIndex, false);
					RestoreNPCGlobals();
					return;
				}
			}
		}
		RestoreNPCGlobals();
	}








private:
	////////////////////////////////////////////////////////////////////////////////////
	// Troop State
	//
	// The troop as a whole can be acting under a number of different "behavior states"
	////////////////////////////////////////////////////////////////////////////////////
	enum ETroopState
	{
		TS_NONE = 0,				// No troop wide activity active

		TS_ADVANCE,		// CHOOSE A NEW ADVANCE TACTIC
		TS_ADVANCE_REGROUP,			// All ents move into squad position
		TS_ADVANCE_SEARCH,			// Slow advance, looking left to right, in formation
		TS_ADVANCE_COVER,			// One at a time moves forward, goes off path, provides cover
		TS_ADVANCE_FORMATION,		// In formation jog to goal location

		TS_ATTACK,		// CHOOSE A NEW ATTACK TACTIC
		TS_ATTACK_LINE,				// Form 2 lines, front kneel, back stand
		TS_ATTACK_FLANK,			// Same As Line, except scouting group attemts to get around other side of target
		TS_ATTACK_SURROUND,			// Get on all sides of target
		TS_ATTACK_COVER,			//

		TS_MAX
	};
	ETroopState		mState;

	Vec3			mFormHead{};
	Vec3			mFormFwd{};
	Vec3			mFormRight{};


	////////////////////////////////////////////////////////////////////////////////////
	// TroopInFormation - A quick check to see if the troop is currently in formation
	////////////////////////////////////////////////////////////////////////////////////
	bool	TroopInFormation()
	{
		float	maxActorRangeSq = ((static_cast<int>(mActors.size())/2) + 2) * mFormSpacingFwd;
		maxActorRangeSq *= maxActorRangeSq;
		for (size_t actorIndex=1; actorIndex<mActors.size(); actorIndex++)
		{
			if (DistanceSq(mActors[actorIndex])>maxActorRangeSq)
			{
				return false;
			}
		}
		return true;
	}

	////////////////////////////////////////////////////////////////////////////////////
	// SActorOrder
	////////////////////////////////////////////////////////////////////////////////////
	struct	SActorOrder
	{
		Vec3	mPosition{};
		int		mCombatPoint;
		bool	mKneelAndShoot;
	};
	std::array<SActorOrder, MAX_ENTS_PER_TROOP>		mOrders;


	////////////////////////////////////////////////////////////////////////////////////
	// LeaderIssueAndUpdateOrders - Tell Everyone Where To Go
	////////////////////////////////////////////////////////////////////////////////////
	void	LeaderIssueAndUpdateOrders(ETroopState NextState)
	{
		int		actorIndex;
		int		actorCount = static_cast<int>(mActors.size());

		// Always Put Guys Closest To The Order Locations In Those Locations
		//-------------------------------------------------------------------
 		for (int orderIndex=1; orderIndex<actorCount; orderIndex++)
		{
			// Don't re-assign points combat point related orders
			//----------------------------------------------------
			if (mOrders[orderIndex].mCombatPoint==-1)
			{
				int		closestActorIndex		= orderIndex;
				float	closestActorDistance	= DistanceSquared(mOrders[orderIndex].mPosition.data(), mActors[orderIndex]->currentOrigin);
				float	currentDistance			= closestActorDistance;
				for (actorIndex=orderIndex+1; actorIndex<actorCount; actorIndex++)
				{
					currentDistance = DistanceSquared(mOrders[orderIndex].mPosition.data(), mActors[actorIndex]->currentOrigin);
					if (currentDistance<closestActorDistance)
					{
						closestActorDistance = currentDistance;
						closestActorIndex = actorIndex;
					}
				}
				if (orderIndex!=closestActorIndex)
				{
					std::swap(mActors[orderIndex], mActors[closestActorIndex]);
				}
			}
		}

		// Now Copy The Orders Out To The Actors
		//---------------------------------------
		for (actorIndex=1; actorIndex<actorCount; actorIndex++)
		{
			VectorCopy(mOrders[actorIndex].mPosition.data(), mActors[actorIndex]->pos1);
		}

// PHASE I - VOICE COMMANDS & ANIMATIONS
//=======================================
		gentity_t*	leader	= mActors[0];

		if (NextState!=mState)
		{
			if (mActors.size()>0)
			{
				switch (NextState)
				{
				case (TS_ADVANCE_REGROUP) :
					{
						break;
					}
				case (TS_ADVANCE_SEARCH) :
					{
						HT_Speech(leader, SPEECH_LOOK, 0);
						break;
					}
				case (TS_ADVANCE_COVER) :
					{
						HT_Speech(leader, SPEECH_COVER, 0);
						NPC_SetAnim(leader, SETANIM_TORSO, TORSO_HANDSIGNAL4, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLDLESS);
						break;
					}
				case (TS_ADVANCE_FORMATION) :
					{
						HT_Speech(leader, SPEECH_ESCAPING, 0);
						break;
					}


				case (TS_ATTACK_LINE) :
					{
						HT_Speech(leader, SPEECH_CHASE, 0);
						NPC_SetAnim(leader, SETANIM_TORSO, TORSO_HANDSIGNAL1, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLDLESS);
						break;
					}
				case (TS_ATTACK_FLANK) :
					{
						HT_Speech(leader, SPEECH_OUTFLANK, 0);
						NPC_SetAnim(leader, SETANIM_TORSO, TORSO_HANDSIGNAL3, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLDLESS);
						break;
					}
				case (TS_ATTACK_SURROUND) :
					{
						HT_Speech(leader, SPEECH_GIVEUP, 0);
						NPC_SetAnim(leader, SETANIM_TORSO, TORSO_HANDSIGNAL2, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLDLESS);
						break;
					}
				case (TS_ATTACK_COVER) :
					{
						HT_Speech(leader, SPEECH_COVER, 0);
						break;
					}
				default:
					{
					}
				}
			}
		}

		// If Attacking, And Not Forced To Reform, Don't Recalculate Orders
		//------------------------------------------------------------------
		else if (NextState>TS_ATTACK && !mTroopReform)
		{
			return;
		}


// PHASE II - COMPUTE THE NEW FORMATION HEAD, FORWARD, AND RIGHT VECTORS
//=======================================================================
		mFormHead	= HTVec3(leader->currentOrigin);
		vec3_t nextFormPos;
		Game_NavNextPosition( leader, mTargetLastKnownPosition.data(), nextFormPos );
		mFormFwd	= HTVec3(nextFormPos) - mFormHead;
		mFormFwd[2] = 0;
		mFormFwd	*= -1.0f;				// Form Forward Goes Behind The Leader
		VectorNormalize(mFormFwd.data());

		mFormRight	= Cross(mFormFwd, Vec3{ 0.0f, 0.0f, 1.0f });


		// Scale Vectors By Spacing Distances
		//------------------------------------
		mFormFwd	*= mFormSpacingFwd;
		mFormRight	*= mFormSpacingRight;

		// If Attacking, Move Head Forward Some To Center On Target
		//----------------------------------------------------------
 		if (NextState>TS_ATTACK)
		{
 			if (!mTroopReform)
			{
				int	FwdNum = ((actorCount/2)+1);
				for (int i=0; i<FwdNum; i++)
				{
					mFormHead -= mFormFwd;
				}
			}
			trace_t	trace;

			mOrders[0].mPosition = mFormHead;

			gi.trace(&trace,
					mActors[0]->currentOrigin,
					mActors[0]->mins,
					mActors[0]->maxs,
					mOrders[0].mPosition.data(),
					mActors[0]->s.number,
					mActors[0]->clipmask,
					(EG2_Collision)0,
					0
					);

			if (trace.fraction<1.0f)
			{
				mOrders[0].mPosition = HTVec3(trace.endpos);
			}
		}
		else
		{
			mOrders[0].mPosition = mTargetLastKnownPosition;
		}

		VectorCopy(mOrders[0].mPosition.data(), mActors[0]->pos1);


// PHASE III - USE FORMATION VECTORS TO COMPUTE ORDERS FOR ALL ACTORS
//====================================================================
		for (actorIndex=1; actorIndex<actorCount; actorIndex++)
		{
			SaveNPCGlobals();
			SetNPCGlobals(mActors[actorIndex]);

			SActorOrder&	Order = mOrders[actorIndex];
			float			FwdScale = (float)((int)((actorIndex+1)/2));
			float			SideScale = ((actorIndex%2)==0)?(-1.0f):(1.0f);

			if (mActors[actorIndex]->NPC->combatPoint!=-1)
			{
				NPC_FreeCombatPoint(mActors[actorIndex]->NPC->combatPoint, qfalse);
				mActors[actorIndex]->NPC->combatPoint = -1;
			}


			Order.mPosition		= mFormHead;
			Order.mCombatPoint	= -1;
			Order.mKneelAndShoot= false;


			// Advance Orders
			//----------------
			if (NextState<TS_ATTACK)
			{
				if ((NextState==TS_ADVANCE_REGROUP) ||	(NextState==TS_ADVANCE_SEARCH) || (NextState==TS_ADVANCE_FORMATION))
				{
					Order.mPosition += mFormFwd * FwdScale;
					Order.mPosition += mFormRight * SideScale;
				}
				else if (NextState==TS_ADVANCE_COVER)
				{
					// TODO: Take Turns Switching Who Is In Front
					Order.mPosition += mFormFwd * FwdScale;
					Order.mPosition += mFormRight * SideScale;
				}
			}

			// Setup Initial Attack Orders
			//-----------------------------
			else
			{
				if (NextState==TS_ATTACK_LINE || (NextState==TS_ATTACK_FLANK && actorIndex<4))
				{
					Order.mPosition += mFormFwd * FwdScale;
					Order.mPosition += mFormRight * SideScale;
				}
				else if (NextState==TS_ATTACK_FLANK && actorIndex>=4)
				{
					int		cpFlags = (CP_HAS_ROUTE|CP_AVOID_ENEMY|CP_CLEAR|CP_COVER|CP_FLANK|CP_APPROACH_ENEMY);
					float	avoidDist = 128.0f;

					Order.mCombatPoint = NPC_FindCombatPointRetry(
											mActors[actorIndex]->currentOrigin,
											mActors[actorIndex]->currentOrigin,
											mActors[actorIndex]->currentOrigin,
											&cpFlags,
											avoidDist,
											0);

					if (Order.mCombatPoint!=-1 && (cpFlags&CP_CLEAR))
					{
						Order.mPosition = HTVec3(level.combatPoints[Order.mCombatPoint].origin);
						NPC_SetCombatPoint(Order.mCombatPoint);
					}
					else
					{
						Order.mPosition += mFormFwd * FwdScale;
						Order.mPosition += mFormRight * SideScale;
					}
				}
				else if (NextState==TS_ATTACK_SURROUND)
				{
					Order.mPosition += mFormFwd * FwdScale;
					Order.mPosition += mFormRight * SideScale;
				}
				else if (NextState==TS_ATTACK_COVER)
				{
					Order.mPosition += mFormFwd * FwdScale;
					Order.mPosition += mFormRight * SideScale;
				}
			}

			if (NextState>=TS_ATTACK)
			{
				trace_t	trace;
				Vec3	OrderUp = Order.mPosition;
				OrderUp[2] += 10.0f;

				gi.trace(&trace,
					Order.mPosition.data(),
					mActors[actorIndex]->mins,
					mActors[actorIndex]->maxs,
					OrderUp.data(),
					mActors[actorIndex]->s.number,
					CONTENTS_SOLID|CONTENTS_TERRAIN|CONTENTS_MONSTERCLIP|CONTENTS_BOTCLIP,
					(EG2_Collision)0,
					0);

				if (trace.startsolid || trace.allsolid)
				{
					int		cpFlags = (CP_HAS_ROUTE|CP_AVOID_ENEMY|CP_CLEAR|CP_COVER|CP_FLANK|CP_APPROACH_ENEMY);
					float	avoidDist = 128.0f;

					Order.mCombatPoint = NPC_FindCombatPointRetry(
											mActors[actorIndex]->currentOrigin,
											mActors[actorIndex]->currentOrigin,
											mActors[actorIndex]->currentOrigin,
											&cpFlags,
											avoidDist,
											0);

					if (Order.mCombatPoint!=-1)
					{
						Order.mPosition = HTVec3(level.combatPoints[Order.mCombatPoint].origin);
						NPC_SetCombatPoint(Order.mCombatPoint);
					}
					else
					{
						Order.mPosition = mOrders[0].mPosition;
					}
				}
			}
			RestoreNPCGlobals();
		}

		mTroopReform = false;
		mState = NextState;
 	}

	////////////////////////////////////////////////////////////////////////////////////
	// SufficientCoverNearby - Look at nearby combat points, see if there is enough
	////////////////////////////////////////////////////////////////////////////////////
	bool	SufficientCoverNearby()
	{
		// TODO: Evaluate Available Combat Points
		return false;
	}








public:
	////////////////////////////////////////////////////////////////////////////////////
	// Update - This is the primary "think" function from the troop
	////////////////////////////////////////////////////////////////////////////////////
	void	Update()
	{
		if (mActors.empty())
		{
			return;
		}
		ScanForTarget(0 /*Q_irand(0, (mActors.size()-1))*/);
		if (mTarget)
		{
			ETroopState NextState			= mState;
			int64_t	TimeSinceLastSeen	= (level.time - mTargetVisableStopTime);
		//	int64_t	TimeVisable			= (mTargetVisableStopTime - mTargetVisableStartTime);
			bool		Attack				= (TimeSinceLastSeen < DF3_MsToUs( 2000 ));

			if (Attack)
			{
				// If Not Currently Attacking, Or We Want To Pick A New Attack Tactic
				//--------------------------------------------------------------------
				if (mState<TS_ATTACK /*|| TODO: Timer To Pick New Tactic */)
				{
					if (TroopInFormation())
					{
						NextState = (mActors.size()>4)?(TS_ATTACK_FLANK):(TS_ATTACK_LINE);
					}
					else
					{
						NextState = (SufficientCoverNearby())?(TS_ATTACK_COVER):(TS_ATTACK_SURROUND);
					}
				}
			}
			else
			{
				if (!TroopInFormation())
				{
					NextState = TS_ADVANCE_REGROUP;
				}
				else
				{
					if (TargetLastKnownPositionVisited())
					{
						NextState = TS_ADVANCE_SEARCH;
					}
					else
					{
						NextState = (TimeSinceLastSeen < DF3_MsToUs( 10000 ))?(TS_ADVANCE_COVER):(TS_ADVANCE_FORMATION);
					}
				}
			}
			LeaderIssueAndUpdateOrders(NextState);

		}
	}

	////////////////////////////////////////////////////////////////////////////////////
	// MergeInto - Merges all actors into anther troop
	////////////////////////////////////////////////////////////////////////////////////
	void	MergeInto(CTroop& Other)
	{
		size_t	numEnts = mActors.size();
		for (size_t i=0; i<numEnts; i++)
		{
			mActors[i]->client->leader = nullptr;
			mActors[i]->NPC->troop = 0;
			Other.AddActor(mActors[i]);
		}
		mActors.clear();

		if (!Other.mTarget && mTarget)
		{
			Other.mTarget							= mTarget;
			Other.mTargetIndex						= mTargetIndex;
			Other.mTargetLastKnownPosition			= mTargetLastKnownPosition;
			Other.mTargetLastKnownPositionVisited	= mTargetLastKnownPositionVisited;
			Other.mTargetLastKnownTime				= mTargetLastKnownTime;
			Other.mTargetVisableStartTime			= mTargetVisableStartTime;
			Other.mTargetVisableStopTime			= mTargetVisableStopTime;
			Other.mTargetVisable					= mTargetVisable;
			Other.mTargetVisablePosition			= mTargetVisablePosition;
			Other.LeaderIssueAndUpdateOrders(mState);
		}
	}

	////////////////////////////////////////////////////////////////////////////////////
	//
	////////////////////////////////////////////////////////////////////////////////////
	gentity_t*	TrackingTarget()
	{
		return mTarget;
	}

	////////////////////////////////////////////////////////////////////////////////////
	//
	////////////////////////////////////////////////////////////////////////////////////
	gentity_t*	TroopLeader()
	{
		return  mActors[0];
	}

	////////////////////////////////////////////////////////////////////////////////////
	//
	////////////////////////////////////////////////////////////////////////////////////
	int64_t	TimeSinceSeenTarget()
	{
		return (level.time - mTargetVisableStopTime);
	}

	////////////////////////////////////////////////////////////////////////////////////
	//
	////////////////////////////////////////////////////////////////////////////////////
	Vec3&		TargetVisablePosition()
	{
		return mTargetVisablePosition;
	}


	////////////////////////////////////////////////////////////////////////////////////
	//
	////////////////////////////////////////////////////////////////////////////////////
	float		FormSpacingFwd()
	{
		return mFormSpacingFwd;
	}

	////////////////////////////////////////////////////////////////////////////////////
	//
	////////////////////////////////////////////////////////////////////////////////////
	gentity_t*	TooCloseToTroopMember(gentity_t* actor)
	{
		for (size_t i=0; i<mActors.size(); i++)
		{
			// Only avoid guys ahead of us in the formation
			//----------------------------------------------
			if (actor==mActors[i])
			{
				return nullptr;
			}
		//	if (mActors[i]->resultspeed<10.0f)
		//	{
		//		continue;
		//	}

			if (i==0)
			{
				if (Distance(actor->currentOrigin, mActors[i]->currentOrigin)<(mFormSpacingFwd*0.5f))
				{
					return mActors[i];
				}
			}
			else
			{
				if (Distance(actor->currentOrigin, mActors[i]->currentOrigin)<(mFormSpacingFwd*0.5f))
				{
					return mActors[i];
				}
			}
		}
		assert("Somehow this actor is not actually in the troop..."==nullptr);
		return nullptr;
	}
};

class CTroopPool
{
	struct Slot
	{
		CTroop	troop;
		bool	used = false;
	};
	std::array<Slot, MAX_TROOPS>	mSlots{};
	int								mCount = 0;

public:
	void clear()
	{
		for (auto &slot : mSlots)
		{
			slot.used = false;
			slot.troop.Initialize(0);
		}
		mCount = 0;
	}

	bool full() const
	{
		return mCount >= MAX_TROOPS;
	}

	int alloc()
	{
		for (int i = 0; i < MAX_TROOPS; ++i)
		{
			if (!mSlots[i].used)
			{
				mSlots[i].used = true;
				++mCount;
				return i + 1; // 1-based handle so 0 means "no troop"
			}
		}
		assert(!"CTroopPool::alloc: pool full");
		return 0;
	}

	void free(int handle)
	{
		const int idx = handle - 1;
		assert(idx >= 0 && idx < MAX_TROOPS && mSlots[idx].used);
		mSlots[idx].used = false;
		mSlots[idx].troop.Initialize(0);
		--mCount;
	}

	CTroop &operator[](int handle)
	{
		const int idx = handle - 1;
		assert(idx >= 0 && idx < MAX_TROOPS && mSlots[idx].used);
		return mSlots[idx].troop;
	}

	bool Active(int idx) const
	{
		return idx >= 0 && idx < MAX_TROOPS && mSlots[idx].used;
	}

	int HandleAt(int idx) const
	{
		return idx + 1;
	}

	CTroop &AtIndex(int idx)
	{
		assert(Active(idx));
		return mSlots[idx].troop;
	}
};
static CTroopPool	mTroops;






////////////////////////////////////////////////////////////////////////////////////////
// Erase All Data, Set To Default Vals Before Entities Spawn
////////////////////////////////////////////////////////////////////////////////////////
void		Troop_Reset()
{
	mTroops.clear();
}

////////////////////////////////////////////////////////////////////////////////////////
// Entities Have Just Spawned, Initialize
////////////////////////////////////////////////////////////////////////////////////////
void		Troop_Initialize()
{
}

////////////////////////////////////////////////////////////////////////////////////////
// Global Update Of All Troops
////////////////////////////////////////////////////////////////////////////////////////
void		Troop_Update()
{
	for (int idx = 0; idx < MAX_TROOPS; ++idx)
	{
		if (mTroops.Active(idx))
		{
			mTroops.AtIndex(idx).Update();
		}
	}
}


////////////////////////////////////////////////////////////////////////////////////////
// Erase All Data, Set To Default Vals Before Entities Spawn
////////////////////////////////////////////////////////////////////////////////////////
void		Trooper_UpdateTroop(gentity_t* actor)
{
	// Try To Join A Troop
	//---------------------
	if (!actor->NPC->troop)
	{
		float		curDist = 0;
		float		closestDist = 0;
		int			closestHandle = 0;
		trace_t		trace;

		for (int idx = 0; idx < MAX_TROOPS; ++idx)
		{
			if (!mTroops.Active(idx))
			{
				continue;
			}
			CTroop &troop = mTroops.AtIndex(idx);
			if (troop.Team()==actor->client->playerTeam)
			{
				curDist = troop.DistanceSq(actor);
				if (curDist<MAX_TROOP_JOIN_DIST2 && (!closestDist || curDist<closestDist))
				{
					// Only Join A Troop If You Can See The Leader
					//---------------------------------------------
					gi.trace(&trace,
						actor->currentOrigin,
						actor->mins,
						actor->maxs,
						troop.TroopLeader()->currentOrigin,
						actor->s.number,
						CONTENTS_SOLID|CONTENTS_TERRAIN|CONTENTS_MONSTERCLIP|CONTENTS_BOTCLIP,
						(EG2_Collision)0,
						0);

					if (!trace.allsolid &&
						!trace.startsolid &&
						(trace.fraction>=1.0f || trace.entityNum==troop.TroopLeader()->s.number))
					{
						closestDist = curDist;
						closestHandle = mTroops.HandleAt(idx);
					}
				}
			}
		}

		// If Found, Add The Actor To It
		//--------------------------------
		if (closestHandle != 0)
		{
			mTroops[closestHandle].AddActor(actor);
		}

		// If We Couldn't Find One, Create A New Troop
		//---------------------------------------------
		else if (!mTroops.full())
		{
			int	nTroopHandle = mTroops.alloc();
			mTroops[nTroopHandle].Initialize(nTroopHandle);
			mTroops[nTroopHandle].AddActor(actor);
		}
	}

	// If This Is A Leader, Then He Is Responsible For Merging Troops
	//----------------------------------------------------------------
	else if (actor->client->leader==actor)
	{
		float		curDist = 0;
		float		closestDist = 0;
		int			closestHandle = 0;

		for (int idx = 0; idx < MAX_TROOPS; ++idx)
		{
			if (!mTroops.Active(idx))
			{
				continue;
			}
			const int handle = mTroops.HandleAt(idx);
			if (handle == actor->NPC->troop)
			{
				continue;
			}
			curDist = mTroops.AtIndex(idx).DistanceSq(actor);
			if ((curDist<MAX_TROOP_MERGE_DIST2) &&
				(!closestDist || curDist<closestDist))
			{
				closestDist = curDist;
				closestHandle = handle;
			}
		}

		if (closestHandle != 0)
		{
			int		oldTroopNum = actor->NPC->troop;
			mTroops[oldTroopNum].MergeInto(mTroops[closestHandle]);
			mTroops.free(oldTroopNum);
		}
	}
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
bool		Trooper_UpdateSmackAway(gentity_t* actor, gentity_t* target)
{
 	if (actor->client->ps.legsAnim==BOTH_MELEE1)
	{
		if (TIMER_Done(actor, "Trooper_SmackAway"))
		{
			Vec3	ActorToTgt = HTVec3(target->currentOrigin) - HTVec3(actor->currentOrigin);
			float	ActorToTgtDist = VectorNormalize(ActorToTgt.data());

			if (ActorToTgtDist<100.0f)
			{
				G_Throw(target, ActorToTgt.data(), 200.0f);
			}
		}
		return true;
	}
	return false;
}


////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void		Trooper_SmackAway(gentity_t* actor, gentity_t* target)
{
	assert(actor && actor->NPC);
 	if (actor->client->ps.legsAnim!=BOTH_MELEE1)
	{
		NPC_SetAnim(actor, SETANIM_BOTH, BOTH_MELEE1, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD);
		TIMER_Set(actor, "Trooper_SmackAway",			actor->client->ps.torsoAnimTimer / 4);
	}
}


////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
bool		Trooper_Kneeling(gentity_t* actor)
{
	return (actor->NPC->aiFlags&NPCAI_KNEEL || actor->client->ps.legsAnim==BOTH_STAND_TO_KNEEL);
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void		Trooper_KneelDown(gentity_t* actor)
{
	assert(actor && actor->NPC);
	if (!Trooper_Kneeling(actor) && level.time>actor->NPC->kneelTime)
	{
		NPC_SetAnim(actor, SETANIM_BOTH, BOTH_STAND_TO_KNEEL, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD);
		actor->NPC->aiFlags |=  NPCAI_KNEEL;
		actor->NPC->kneelTime = level.time + DF3_MsToUs( Q_irand(3000, 6000) );
	}
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void		Trooper_StandUp(gentity_t* actor, bool always=false)
{
	assert(actor && actor->NPC);
	if (Trooper_Kneeling(actor) && (always || level.time>actor->NPC->kneelTime))
	{
		actor->NPC->aiFlags &= ~NPCAI_KNEEL;
		NPC_SetAnim(actor, SETANIM_BOTH, BOTH_KNEEL_TO_STAND, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD);
		actor->NPC->kneelTime = level.time + DF3_MsToUs( Q_irand(3000, 6000) );
	}
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
int			Trooper_CanHitTarget(gentity_t* actor, gentity_t* target, CTroop& troop, float& MuzzleToTargetDistance, Vec3& MuzzleToTarget)
{
	trace_t	tr;
	Vec3	MuzzlePoint = HTVec3(actor->currentOrigin);
	 		CalcEntitySpot(actor, SPOT_WEAPON, MuzzlePoint.data());

			MuzzleToTarget = troop.TargetVisablePosition() - MuzzlePoint;
			MuzzleToTargetDistance	= VectorNormalize(MuzzleToTarget.data());


	Vec3	MuzzleDirection{};
			AngleVectors(actor->currentAngles, MuzzleDirection.data(), nullptr, nullptr);

	// Aiming In The Right Direction?
	//--------------------------------
	if (Dot(MuzzleDirection, MuzzleToTarget)>0.95f)
	{
		// Clear Line Of Sight To Target?
		//--------------------------------
		gi.trace(&tr, MuzzlePoint.data(), nullptr, nullptr, troop.TargetVisablePosition().data(), actor->s.number, MASK_SHOT, (EG2_Collision)0, 0);
		if (tr.startsolid || tr.allsolid)
		{
			return ENTITYNUM_NONE;
		}
		if (tr.entityNum==target->s.number || tr.fraction>0.9f)
		{
			return target->s.number;
		}
		return tr.entityNum;
	}
	return ENTITYNUM_NONE;
}


////////////////////////////////////////////////////////////////////////////////////////
// Run The Per Trooper Update
////////////////////////////////////////////////////////////////////////////////////////
void		Trooper_Think(gentity_t* actor)
{
	gentity_t* target = (actor->NPC->troop)?(mTroops[actor->NPC->troop].TrackingTarget()):(nullptr);
	if (target)
	{
		G_SetEnemy(actor, target);

		CTroop&		troop		= mTroops[actor->NPC->troop];
		bool		AtPos		= (Game_NavReachedPoint( actor, actor->pos1, 10.0f ) != qfalse);
		int			traceTgt	= ENTITYNUM_NONE;
		bool		traced		= false;
		bool		inSmackAway	= false;

		float		MuzzleToTargetDistance = 0.0f;
		Vec3		MuzzleToTarget{};

		if (actor->NPC->combatPoint!=-1)
		{
			traceTgt	= Trooper_CanHitTarget(actor, target, troop, MuzzleToTargetDistance, MuzzleToTarget);
			traced		= true;
			if (traceTgt==target->s.number)
			{
				AtPos = true;
			}
		}


		// Smack!
		//-------
		if (Trooper_UpdateSmackAway(actor, target))
		{
			traced		= true;
			AtPos		= true;
			inSmackAway = true;
		}


		if (false)
		{
			CG_DrawEdge(actor->currentOrigin, actor->pos1, EDGE_IMPACT_SAFE);
		}

		// If There, Stop Moving
		//-----------------------
		{
	 		gentity_t*	fleeFrom = troop.TooCloseToTroopMember(actor);
			if ( fleeFrom )
			{
				AtPos = false;
			}
			if ( !AtPos )
			{
				Trooper_StandUp( actor, true );
			}
			qboolean atPosFlag = AtPos ? qtrue : qfalse;
			Game_NavTrooperSteer( actor, NPC, fleeFrom, &atPosFlag, &ucmd );
			AtPos = ( atPosFlag != qfalse );
		}




		// If There And Target Was Recently Visable
		//------------------------------------------
		if (AtPos && (troop.TimeSinceSeenTarget() < DF3_MsToUs( 1500 )))
		{
			if (!traced)
			{
				traceTgt = Trooper_CanHitTarget(actor, target, troop, MuzzleToTargetDistance, MuzzleToTarget);
			}

			// Shoot!
			//--------
			if (traceTgt==target->s.number)
			{
				WeaponThink(qtrue);
			}
			else if (!inSmackAway)
			{
				// Otherwise, If Kneeling, Get Up!
				//---------------------------------
				if (Trooper_Kneeling(actor))
				{
					Trooper_StandUp(actor);
				}

				// If The Enemy Is Close Enough, Smack Him Away
				//----------------------------------------------
				else if (MuzzleToTargetDistance<40.0f)
				{
					Trooper_SmackAway(actor, target);
				}

				// If We Would Have It A Friend, Ask Him To Kneel
				//------------------------------------------------
				else if (traceTgt!=ENTITYNUM_NONE &&
							traceTgt!=ENTITYNUM_WORLD &&
							g_entities[traceTgt].client &&
							g_entities[traceTgt].NPC &&
							g_entities[traceTgt].client->playerTeam==actor->client->playerTeam &&
							NPC_IsTrooper(&g_entities[traceTgt]) &&
							g_entities[traceTgt].resultspeed<1.0f &&
							!(g_entities[traceTgt].NPC->aiFlags & NPCAI_KNEEL))
				{
					Trooper_KneelDown(&g_entities[traceTgt]);
				}
			}


			// Convert To Angles And Set That As Our Desired Look Direction
			//--------------------------------------------------------------
 			if (MuzzleToTargetDistance>100)
			{
				vec3_t aimAngles;
				vectoangles(MuzzleToTarget.data(), aimAngles);

				NPCInfo->desiredYaw		= aimAngles[YAW];
				NPCInfo->desiredPitch	= aimAngles[PITCH];
			}
			else
			{
				MuzzleToTarget  = troop.TargetVisablePosition();
				MuzzleToTarget[2] -= 20.0f;					// Aim Lower
				MuzzleToTarget	-= HTVec3(actor->currentOrigin);
				VectorNormalize(MuzzleToTarget.data());
				vec3_t aimAngles;
				vectoangles(MuzzleToTarget.data(), aimAngles);

				NPCInfo->desiredYaw		= aimAngles[YAW];
				NPCInfo->desiredPitch	= aimAngles[PITCH];
			}
		}

		NPC_UpdateAngles( qtrue, qtrue );

		if (Trooper_Kneeling(actor))
		{
			ucmd.upmove = -127;			// Set Crouch Height
		}
	}




	else
	{
		NPC_BSST_Default();
	}
}



////////////////////////////////////////////////////////////////////////////////////////
/*
-------------------------
NPC_BehaviorSet_Trooper
-------------------------
*/
////////////////////////////////////////////////////////////////////////////////////////
void NPC_BehaviorSet_Trooper( int bState )
{
	Trooper_UpdateTroop(NPC);
	switch( bState )
	{
	case BS_STAND_GUARD:
	case BS_PATROL:
	case BS_STAND_AND_SHOOT:
	case BS_HUNT_AND_KILL:
	case BS_DEFAULT:
		Trooper_Think(NPC);
		break;

	case BS_INVESTIGATE:
		NPC_BSST_Investigate();
		break;

	case BS_SLEEP:
		NPC_BSST_Sleep();
		break;

	default:
		Trooper_Think(NPC);
		break;
	}
}

////////////////////////////////////////////////////////////////////////////////////////
// IsTrooper - return true if you want a given actor to use trooper AI
////////////////////////////////////////////////////////////////////////////////////////
bool NPC_IsTrooper(gentity_t* actor)
{
	return (
		actor &&
		actor->NPC &&
		actor->s.weapon &&
		!!(actor->NPC->scriptFlags&SCF_NO_GROUPS)// &&
//		 !(actor->NPC->scriptFlags&SCF_CHASE_ENEMIES)
		 );
}

void NPC_LeaveTroop(gentity_t* actor)
{
	assert(actor->NPC->troop);
	int wasInTroop = actor->NPC->troop;
	mTroops[actor->NPC->troop].RemoveActor(actor);
	if (mTroops[wasInTroop].Empty())
	{
		mTroops.free(wasInTroop);
	}
}


