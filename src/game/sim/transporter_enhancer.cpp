/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "transporter_enhancer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "ammo.h"
#include "archive.h"
#include "cloak_system.h"
#include "entity.h"
#include "phaser_modes.h"
#include "player.h"
#include "progression_system.h"
#include "scriptslave.h"
#include "squad_command.h"
#include "trigger.h"
#endif

namespace hz_sim
{
namespace
{

bool PointInZone( const float p[3], const InterferenceZoneInfo& z )
{
	return p[0] >= z.mins[0] && p[0] <= z.maxs[0] &&
		   p[1] >= z.mins[1] && p[1] <= z.maxs[1] &&
		   p[2] >= z.mins[2] && p[2] <= z.maxs[2];
}

void ClampPointDistance( const float origin[3], const float target[3], float maxDist, float out[3] )
{
	const float dx = target[0] - origin[0];
	const float dy = target[1] - origin[1];
	const float dz = target[2] - origin[2];
	const float distSq = dx * dx + dy * dy + dz * dz;
	if ( distSq <= maxDist * maxDist || distSq <= 1e-8f )
	{
		out[0] = target[0];
		out[1] = target[1];
		out[2] = target[2];
		return;
	}
	const float scale = maxDist / std::sqrt( distSq );
	out[0] = origin[0] + dx * scale;
	out[1] = origin[1] + dy * scale;
	out[2] = origin[2] + dz * scale;
}

template <typename T>
void WritePod( std::vector<uint8_t>& out, const T& val )
{
	const uint8_t* p = reinterpret_cast<const uint8_t*>( &val );
	out.insert( out.end(), p, p + sizeof( T ) );
}

template <typename T>
bool ReadPod( const std::vector<uint8_t>& in, size_t& offset, T& val )
{
	if ( offset + sizeof( T ) > in.size() )
	{
		return false;
	}
	std::memcpy( &val, in.data() + offset, sizeof( T ) );
	offset += sizeof( T );
	return true;
}

} // namespace

TransporterEnhancerManager& TransporterEnhancerManager::Get()
{
	static TransporterEnhancerManager instance;
	return instance;
}

void TransporterEnhancerManager::Reset()
{
	nodes_.clear();
	zones_.clear();
	supplyCratesBeamed_ = 0;
	reinforcementRequests_ = 0;
	evacuationsCompleted_ = 0;
	supplyCooldownSec_ = 0.0f;
	reinforcementCooldownSec_ = 0.0f;
	evacuateCooldownSec_ = 0.0f;
	tacticalTurret_ = TacticalTurretState{};
	tacticalTurret_.remainingSec = 0.0f;
	activeSupplyCrate_ = ActiveSupplyCrate{};
	tacticalTurretReadyAtSec_ = -1e9f;
	tacticalSupplyReadyAtSec_ = -1e9f;
	tacticalBlinkReadyAtSec_ = -1e9f;
}

void TransporterEnhancerManager::SetTraceCallback( TransporterTraceCallback cb )
{
	traceCallback_ = cb;
}

void TransporterEnhancerManager::Tick( float dt )
{
	if ( dt <= 0.0f )
	{
		return;
	}
	supplyCooldownSec_ = std::max( 0.0f, supplyCooldownSec_ - dt );
	reinforcementCooldownSec_ = std::max( 0.0f, reinforcementCooldownSec_ - dt );
	evacuateCooldownSec_ = std::max( 0.0f, evacuateCooldownSec_ - dt );
}

int TransporterEnhancerManager::PlaceEnhancer( const float origin[3] )
{
	if ( nodes_.size() >= 3u )
	{
		return -1;
	}
	PatternEnhancerNode node;
	node.id = static_cast<int>( nodes_.size() ) + 1;
	if ( origin )
	{
		node.origin[0] = origin[0];
		node.origin[1] = origin[1];
		node.origin[2] = origin[2];
	}
	node.active = true;
	nodes_.push_back( node );
	return node.id;
}

void TransporterEnhancerManager::ClearEnhancers()
{
	nodes_.clear();
}

int TransporterEnhancerManager::GetPlacedCount() const
{
	return static_cast<int>( nodes_.size() );
}

const std::vector<PatternEnhancerNode>& TransporterEnhancerManager::GetNodes() const
{
	return nodes_;
}

bool TransporterEnhancerManager::GetCenterPoint( float out[3] ) const
{
	if ( !out || nodes_.empty() )
	{
		return false;
	}
	out[0] = out[1] = out[2] = 0.0f;
	for ( const PatternEnhancerNode& n : nodes_ )
	{
		out[0] += n.origin[0];
		out[1] += n.origin[1];
		out[2] += n.origin[2];
	}
	const float inv = 1.0f / static_cast<float>( nodes_.size() );
	out[0] *= inv;
	out[1] *= inv;
	out[2] *= inv;
	return true;
}

void TransporterEnhancerManager::RegisterInterferenceZone( int id, const float mins[3], const float maxs[3], bool active )
{
	for ( InterferenceZoneInfo& z : zones_ )
	{
		if ( z.id == id )
		{
			if ( mins && maxs )
			{
				for ( int k = 0; k < 3; ++k )
				{
					z.mins[k] = std::min( mins[k], maxs[k] );
					z.maxs[k] = std::max( mins[k], maxs[k] );
				}
			}
			z.active = active;
			return;
		}
	}
	InterferenceZoneInfo z;
	z.id = id;
	if ( mins && maxs )
	{
		for ( int k = 0; k < 3; ++k )
		{
			z.mins[k] = std::min( mins[k], maxs[k] );
			z.maxs[k] = std::max( mins[k], maxs[k] );
		}
	}
	z.active = active;
	zones_.push_back( z );
}

void TransporterEnhancerManager::SetInterferenceZoneActive( int id, bool active )
{
	for ( InterferenceZoneInfo& z : zones_ )
	{
		if ( z.id == id )
		{
			z.active = active;
			return;
		}
	}
}

bool TransporterEnhancerManager::IsPointInInterference( const float origin[3] ) const
{
	if ( !origin )
	{
		return false;
	}
	for ( const InterferenceZoneInfo& z : zones_ )
	{
		if ( z.active && PointInZone( origin, z ) )
		{
			return true;
		}
	}
	return false;
}

bool TransporterEnhancerManager::CanBeamAt( const float origin[3] ) const
{
	if ( !IsPointInInterference( origin ) )
	{
		return true;
	}
	return IsTriangleValid();
}

bool TransporterEnhancerManager::IsTriangleValid( float minDist, float maxDist ) const
{
	if ( nodes_.size() < 3u )
	{
		return false;
	}
	for ( size_t i = 0; i < 3u; ++i )
	{
		for ( int k = 0; k < 3; ++k )
		{
			if ( !std::isfinite( nodes_[i].origin[k] ) )
			{
				return false;
			}
		}
	}
	for ( size_t i = 0; i < 3u; ++i )
	{
		for ( size_t j = i + 1u; j < 3u; ++j )
		{
			const float dx = nodes_[i].origin[0] - nodes_[j].origin[0];
			const float dy = nodes_[i].origin[1] - nodes_[j].origin[1];
			const float dz = nodes_[i].origin[2] - nodes_[j].origin[2];
			const float d = std::sqrt( dx * dx + dy * dy + dz * dz );
			if ( !std::isfinite( d ) || d < minDist || d > maxDist )
			{
				return false;
			}
		}
	}
	const float abx = nodes_[1].origin[0] - nodes_[0].origin[0];
	const float aby = nodes_[1].origin[1] - nodes_[0].origin[1];
	const float abz = nodes_[1].origin[2] - nodes_[0].origin[2];
	const float acx = nodes_[2].origin[0] - nodes_[0].origin[0];
	const float acy = nodes_[2].origin[1] - nodes_[0].origin[1];
	const float acz = nodes_[2].origin[2] - nodes_[0].origin[2];
	const float cx = aby * acz - abz * acy;
	const float cy = abz * acx - abx * acz;
	const float cz = abx * acy - aby * acx;
	const float area2 = std::sqrt( cx * cx + cy * cy + cz * cz );
	if ( !std::isfinite( area2 ) || area2 < minDist * minDist * 0.1f )
	{
		return false;
	}
	return true;
}

bool TransporterEnhancerManager::ExecuteBeamAction( EnhancerBeamAction action )
{
	if ( !IsTriangleValid() )
	{
		return false;
	}
	switch ( action )
	{
	case EnhancerBeamAction::SupplyCrate:
		if ( supplyCooldownSec_ > 0.0f )
		{
			return false;
		}
		supplyCooldownSec_ = kBeamCooldownSec;
		++supplyCratesBeamed_;
		break;
	case EnhancerBeamAction::Reinforcement:
		if ( reinforcementCooldownSec_ > 0.0f )
		{
			return false;
		}
		reinforcementCooldownSec_ = kBeamCooldownSec;
		++reinforcementRequests_;
		break;
	case EnhancerBeamAction::EvacuateWounded:
		if ( evacuateCooldownSec_ > 0.0f )
		{
			return false;
		}
		evacuateCooldownSec_ = kBeamCooldownSec;
		++evacuationsCompleted_;
		break;
	}

#ifdef HAZARD_SIM_MODULE
	float center[3]{};
	GetCenterPoint( center );
	const Vector beamOrigin( center[0], center[1], center[2] + 16.0f );
	Player* pl = ( g_entities && g_entities[0].inuse && g_entities[0].entity && g_entities[0].entity->isSubclassOf( Player ) )
		? static_cast<Player*>( g_entities[0].entity )
		: nullptr;

	if ( action == EnhancerBeamAction::SupplyCrate )
	{
		static const char* kSupplyModels[] = {
			"models/item/ammo_large.tik",
			"models/item/ammo_small.tik",
			"models/powerups/ammo_energy.tik",
			"models/enviro/crate-k7-32x32.tik"
		};
		const char* modelPath = nullptr;
		for ( const char* cand : kSupplyModels )
		{
			if ( gi.FS_ReadFile( cand, nullptr, qtrue ) > 0 )
			{
				modelPath = cand;
				break;
			}
		}
		if ( modelPath )
		{
			AmmoEntity* crate = new AmmoEntity;
			crate->setModel( modelPath );
			crate->CancelEventsOfType( EV_ProcessInitCommands );
			if ( crate->edict->s.modelindex > 0 )
			{
				crate->ProcessInitCommands( crate->edict->s.modelindex );
			}
			crate->setName( "Plasma" );
			crate->setAmount( 60.0f );
			crate->setSize( Vector( -16.0f, -16.0f, 0.0f ), Vector( 16.0f, 16.0f, 32.0f ) );
			crate->setOrigin( beamOrigin );
			crate->PlaceItem();
			crate->setCustomShader( "energy: transporter" );
			crate->PostEvent( EV_FadeOut, 45.0f );
		}
		if ( pl )
		{
			pl->GiveAmmo( "Fed", 30, false );
			pl->GiveAmmo( "Plasma", 30, false );
			pl->GiveAmmo( "Idryll", 30, false );
			pl->AddToMyArmor( 25.0f );
			pl->AddHealth( 25.0f, pl->max_health );
			pl->Sound( "snd_use", CHAN_ITEM );
		}
	}
	else if ( action == EnhancerBeamAction::Reinforcement )
	{
		auto& sq = SquadCommandManager::Get();
		SquadMemberTelemetry team[kMaxSquadMembers];
		sq.GetTelemetry( team );

		int chosenSlot = -1;
		Actor* chosenActor = nullptr;
		bool needsRelocate = false;
		for ( int pass = 0; pass < 2 && !chosenActor; ++pass )
		{
			for ( int i = 0; i < kMaxSquadMembers; ++i )
			{
				const SquadMemberRuntime* rt = sq.GetMemberRuntime( i );
				if ( !rt || !rt->active )
				{
					continue;
				}
				const bool isDownOrDead = rt->dead || rt->downed || team[i].healthPct <= 0;
				if ( pass == 0 && !isDownOrDead )
				{
					continue;
				}
				if ( rt->entNum >= 0 && rt->entNum < globals.num_entities &&
					 g_entities[rt->entNum].inuse && g_entities[rt->entNum].entity &&
					 g_entities[rt->entNum].entity->isSubclassOf( Actor ) )
				{
					chosenSlot = i;
					chosenActor = static_cast<Actor*>( g_entities[rt->entNum].entity );
					needsRelocate = isDownOrDead || ( chosenActor->deadflag != DEAD_NO );
					break;
				}
			}
		}
		if ( !chosenActor )
		{
			for ( gentity_t* ed = active_edicts.next; ed != &active_edicts; ed = ed->next )
			{
				if ( !ed->inuse || !ed->entity || !ed->entity->isSubclassOf( Actor ) )
				{
					continue;
				}
				Actor* act = static_cast<Actor*>( ed->entity );
				if ( act->actortype == IS_TEAMMATE && ( act->deadflag || act->IsActorDowned() || act->health < act->max_health ) )
				{
					chosenActor = act;
					chosenSlot = sq.FindSlotByEntNum( act->entnum );
					needsRelocate = ( act->deadflag != DEAD_NO ) || act->IsActorDowned();
					break;
				}
			}
		}
		if ( chosenActor )
		{
			if ( chosenActor->IsActorDowned() )
			{
				chosenActor->ReviveActorFromDowned();
			}
			const float fullHp = std::max( 100.0f, chosenActor->max_health );
			chosenActor->deadflag = DEAD_NO;
			chosenActor->_downedState = false;
			chosenActor->_stunnedUnconscious = false;
			chosenActor->SetActorFlag( ACTOR_FLAG_STUNNED, false );
			chosenActor->stunned_end_time = 0.0f;
			chosenActor->stopStasis();
			ClearStunnedActor( chosenActor->entnum );
			chosenActor->setHealth( fullHp );
			chosenActor->takedamage = DAMAGE_AIM;
			chosenActor->setSolidType( SOLID_BBOX );
			chosenActor->showModel();
			chosenActor->edict->s.eFlags &= ~kEfActorDowned;
			chosenActor->TurnAIOn();
			const Vector dest = pl ? ( pl->origin + Vector( 64.0f, 0.0f, 8.0f ) ) : beamOrigin;
			if ( needsRelocate || chosenActor->DistanceTo( dest ) > 512.0f )
			{
				chosenActor->setOrigin( dest );
				chosenActor->velocity = vec_zero;
			}
			chosenActor->setCustomShader( "energy: transporter" );
		}
		if ( chosenSlot >= 0 )
		{
			sq.SetMemberDowned( chosenSlot, false );
			sq.SetMemberDead( chosenSlot, false );
			team[chosenSlot].healthPct = 100;
			team[chosenSlot].shieldPct = 100;
			team[chosenSlot].status = SQUAD_STATUS_READY;
			sq.SetMemberTelemetry( chosenSlot, team[chosenSlot] );
		}
	}
	else if ( action == EnhancerBeamAction::EvacuateWounded )
	{
		// Medical stasis beam: heal injured friendlies/teammates in place (never EV_Remove mission NPCs).
		int stabilizedCount = 0;
		for ( gentity_t* ed = active_edicts.next; ed != &active_edicts; ed = ed->next )
		{
			if ( !ed->inuse || !ed->entity || !ed->entity->isSubclassOf( Actor ) )
			{
				continue;
			}
			Actor* act = static_cast<Actor*>( ed->entity );
			if ( act->actortype != IS_FRIEND && act->actortype != IS_TEAMMATE )
			{
				continue;
			}
			if ( act->DistanceTo( beamOrigin ) > 640.0f )
			{
				continue;
			}
			const bool isInjured = ( act->health < act->max_health ) || act->IsActorDowned() ||
								   act->deadflag || act->GetActorFlag( ACTOR_FLAG_STUNNED ) ||
								   IsActorStunned( act->entnum, level.time );
			if ( !isInjured )
			{
				continue;
			}
			if ( act->IsActorDowned() )
			{
				act->ReviveActorFromDowned();
			}
			if ( act->deadflag )
			{
				act->deadflag = DEAD_NO;
				act->takedamage = DAMAGE_AIM;
				act->TurnAIOn();
			}
			act->_stunnedUnconscious = false;
			act->SetActorFlag( ACTOR_FLAG_STUNNED, false );
			act->stunned_end_time = 0.0f;
			act->stopStasis();
			ClearStunnedActor( act->entnum );
			act->setHealth( std::max( 100.0f, act->max_health ) );
			act->setCustomShader( "energy: transporter" );
			++stabilizedCount;
		}
		if ( stabilizedCount > 0 )
		{
			ProgressionSystem::Get().AddResearchData( ResearchCategory::Bio, 25 );
		}
	}
#endif
	return true;
}

int TransporterEnhancerManager::GetSupplyCrateCount() const
{
	return supplyCratesBeamed_;
}

bool TransporterEnhancerManager::TriggerTacticalTransport( TacticalTransportAction action,
														   const float playerPos[3],
														   const float aimPos[3],
														   float playerYawDeg,
														   float nowSec,
														   TacticalTransportResult& out )
{
	out = TacticalTransportResult{};
	out.action = action;
	if ( !playerPos || !aimPos || action == TacticalTransportAction::None )
	{
		return false;
	}

	const float cdRem = GetTacticalCooldownRemaining( action, nowSec );
	if ( cdRem > 0.0f )
	{
		out.cooldownSec = cdRem;
		return false;
	}

	static constexpr float kPlayerHullMins[3] = { -18.0f, -18.0f, 0.0f };
	static constexpr float kPlayerHullMaxs[3] = { 18.0f, 18.0f, 72.0f };
	static constexpr float kPropHullMins[3] = { -16.0f, -16.0f, 0.0f };
	static constexpr float kPropHullMaxs[3] = { 16.0f, 16.0f, 36.0f };

	const auto clampDestWithTrace = [this, playerPos]( float dest[3], const float mins[3], const float maxs[3], bool requireMinMove ) -> bool {
		if ( !traceCallback_ )
		{
			return true;
		}
		TransporterTraceHit hit{};
		hit.endPos[0] = dest[0];
		hit.endPos[1] = dest[1];
		hit.endPos[2] = dest[2];
		traceCallback_( playerPos, dest, mins, maxs, hit );
		if ( hit.startSolid )
		{
			return false;
		}
		if ( hit.hit )
		{
			float nx = hit.normal[0];
			float ny = hit.normal[1];
			float nz = hit.normal[2];
			const float nLen = std::sqrt( nx * nx + ny * ny + nz * nz );
			if ( nLen > 1e-5f )
			{
				nx /= nLen;
				ny /= nLen;
				nz /= nLen;
			}
			else
			{
				nx = 0.0f;
				ny = 0.0f;
				nz = 1.0f;
			}
			dest[0] = hit.endPos[0] + nx * 2.0f;
			dest[1] = hit.endPos[1] + ny * 2.0f;
			dest[2] = hit.endPos[2] + nz * 2.0f;
			if ( requireMinMove )
			{
				const float mdx = dest[0] - playerPos[0];
				const float mdy = dest[1] - playerPos[1];
				const float mdz = dest[2] - playerPos[2];
				if ( mdx * mdx + mdy * mdy + mdz * mdz < 8.0f * 8.0f )
				{
					return false;
				}
			}
		}
		return true;
	};

	float dest[3]{};
	switch ( action )
	{
	case TacticalTransportAction::BeamAutoTurret:
		ClampPointDistance( playerPos, aimPos, kTurretDeployMaxDist, dest );
		if ( !clampDestWithTrace( dest, kPropHullMins, kPropHullMaxs, false ) || !CanBeamAt( dest ) )
		{
			return false;
		}
		tacticalTurret_.active = true;
		std::memcpy( tacticalTurret_.pos, dest, sizeof( tacticalTurret_.pos ) );
		tacticalTurret_.yawDeg = playerYawDeg;
		tacticalTurret_.remainingSec = kAutoTurretDurationSec;
		tacticalTurret_.fireTimerSec = 0.0f;
		tacticalTurret_.nextFireTimeSec = -1e9f;
		tacticalTurretReadyAtSec_ = nowSec + kAutoTurretCooldownSec;
		out.succeeded = true;
		std::memcpy( out.targetPos, dest, sizeof( out.targetPos ) );
		out.cooldownSec = kAutoTurretCooldownSec;
		return true;

	case TacticalTransportAction::BeamSupplyCrate:
		ClampPointDistance( playerPos, aimPos, kSupplyDeployMaxDist, dest );
		if ( !clampDestWithTrace( dest, kPropHullMins, kPropHullMaxs, false ) || !CanBeamAt( dest ) )
		{
			return false;
		}
		tacticalSupplyReadyAtSec_ = nowSec + kSupplyCrateCooldownSec;
		++supplyCratesBeamed_;
		activeSupplyCrate_.active = true;
		std::memcpy( activeSupplyCrate_.pos, dest, sizeof( activeSupplyCrate_.pos ) );
		activeSupplyCrate_.remainingSec = kSupplyCrateDurationSec;
		activeSupplyCrate_.healthBonus = 35.0f;
		activeSupplyCrate_.armorBonus = 20.0f;
		activeSupplyCrate_.ammoRefillFrac = 0.50f;
#ifdef HAZARD_SIM_MODULE
		if ( gi.FS_ReadFile != nullptr )
		{
			static const char* kSupplyModels[] = {
				"models/item/ammo_large.tik",
				"models/item/ammo_small.tik",
				"models/powerups/ammo_energy.tik",
				"models/enviro/crate-k7-32x32.tik"
			};
			const char* modelPath = nullptr;
			for ( const char* cand : kSupplyModels )
			{
				if ( gi.FS_ReadFile( cand, nullptr, qtrue ) > 0 )
				{
					modelPath = cand;
					break;
				}
			}
			if ( modelPath )
			{
				AmmoEntity* crate = new AmmoEntity;
				crate->setModel( modelPath );
				crate->CancelEventsOfType( EV_ProcessInitCommands );
				if ( crate->edict->s.modelindex > 0 )
				{
					crate->ProcessInitCommands( crate->edict->s.modelindex );
				}
				crate->setName( "Plasma" );
				crate->setAmount( 60.0f );
				crate->setSize( Vector( -16.0f, -16.0f, 0.0f ), Vector( 16.0f, 16.0f, 32.0f ) );
				crate->setOrigin( Vector( dest[0], dest[1], dest[2] + 16.0f ) );
				crate->PlaceItem();
				crate->setCustomShader( "energy: transporter" );
				crate->PostEvent( EV_FadeOut, kSupplyCrateDurationSec );
			}
		}
#endif
		out.succeeded = true;
		std::memcpy( out.targetPos, dest, sizeof( out.targetPos ) );
		out.healthRestored = activeSupplyCrate_.healthBonus;
		out.ammoRefillFrac = activeSupplyCrate_.ammoRefillFrac;
		out.cooldownSec = kSupplyCrateCooldownSec;
		return true;

	case TacticalTransportAction::SiteToSiteBlink:
	{
		// Prefer nearest placed Pattern Enhancer within 960u; otherwise clamp toward aimPos <= 640u.
		bool snappedToEnhancer = false;
		float bestDistSq = kEnhancerBlinkSnapDist * kEnhancerBlinkSnapDist;
		for ( const PatternEnhancerNode& node : nodes_ )
		{
			if ( !node.active )
			{
				continue;
			}
			const float dx = node.origin[0] - playerPos[0];
			const float dy = node.origin[1] - playerPos[1];
			const float dz = node.origin[2] - playerPos[2];
			const float dSq = dx * dx + dy * dy + dz * dz;
			if ( dSq <= bestDistSq && dSq >= 16.0f * 16.0f )
			{
				bestDistSq = dSq;
				std::memcpy( dest, node.origin, sizeof( dest ) );
				snappedToEnhancer = true;
			}
		}
		if ( !snappedToEnhancer )
		{
			ClampPointDistance( playerPos, aimPos, kMaxSiteToSiteBlinkDist, dest );
		}
		if ( !clampDestWithTrace( dest, kPlayerHullMins, kPlayerHullMaxs, true ) || !CanBeamAt( dest ) )
		{
			return false;
		}
		tacticalBlinkReadyAtSec_ = nowSec + kSiteToSiteBlinkCooldownSec;
		out.succeeded = true;
		std::memcpy( out.targetPos, dest, sizeof( out.targetPos ) );
		out.cooldownSec = kSiteToSiteBlinkCooldownSec;
		return true;
	}

	case TacticalTransportAction::None:
	default:
		return false;
	}
}

void TransporterEnhancerManager::TickTacticalTransports( float dtSec, float nowSec )
{
	(void)nowSec;
	if ( !( dtSec > 0.0f ) )
	{
		return;
	}
	if ( tacticalTurret_.active )
	{
		tacticalTurret_.remainingSec = std::max( 0.0f, tacticalTurret_.remainingSec - dtSec );
		tacticalTurret_.fireTimerSec = std::max( 0.0f, tacticalTurret_.fireTimerSec - dtSec );
		if ( tacticalTurret_.fireTimerSec <= 0.0f )
		{
			tacticalTurret_.nextFireTimeSec = -1e9f;
		}
		if ( tacticalTurret_.remainingSec <= 0.0f )
		{
			tacticalTurret_.active = false;
			tacticalTurret_.fireTimerSec = 0.0f;
			tacticalTurret_.nextFireTimeSec = -1e9f;
		}
	}
	if ( activeSupplyCrate_.active )
	{
		activeSupplyCrate_.remainingSec = std::max( 0.0f, activeSupplyCrate_.remainingSec - dtSec );
		if ( activeSupplyCrate_.remainingSec <= 0.0f )
		{
			activeSupplyCrate_.active = false;
		}
	}
}

const TacticalTurretState& TransporterEnhancerManager::GetTacticalTurret() const
{
	return tacticalTurret_;
}

bool TransporterEnhancerManager::TryFireTacticalTurret( float nowSec,
														int targetEntNum,
														const float targetPos[3],
														TacticalTurretShot& out )
{
	out = TacticalTurretShot{};
	if ( !tacticalTurret_.active || tacticalTurret_.remainingSec <= 0.0f || targetEntNum < 0 || !targetPos )
	{
		return false;
	}
	if ( nowSec < tacticalTurret_.nextFireTimeSec )
	{
		return false;
	}
	const float dx = targetPos[0] - tacticalTurret_.pos[0];
	const float dy = targetPos[1] - tacticalTurret_.pos[1];
	const float dz = targetPos[2] - tacticalTurret_.pos[2];
	const float distSq = dx * dx + dy * dy + dz * dz;
	if ( !std::isfinite( distSq ) || distSq > kTurretMaxRange * kTurretMaxRange )
	{
		return false;
	}
	if ( dx * dx + dy * dy > 1e-4f )
	{
		tacticalTurret_.yawDeg = std::atan2( dy, dx ) * ( 180.0f / 3.14159265358979323846f );
	}
	tacticalTurret_.fireTimerSec = kTurretFireIntervalSec;
	tacticalTurret_.nextFireTimeSec = nowSec + kTurretFireIntervalSec;

	out.from[0] = tacticalTurret_.pos[0];
	out.from[1] = tacticalTurret_.pos[1];
	out.from[2] = tacticalTurret_.pos[2] + 32.0f;
	out.to[0] = targetPos[0];
	out.to[1] = targetPos[1];
	out.to[2] = targetPos[2];
	out.targetEntNum = targetEntNum;
	out.damage = kTurretShotDamage;
	return true;
}

const ActiveSupplyCrate& TransporterEnhancerManager::GetActiveSupplyCrate() const
{
	return activeSupplyCrate_;
}

bool TransporterEnhancerManager::TryPickupSupplyCrate( const float playerPos[3],
													   float pickupRadius,
													   SupplyCratePickupResult& out )
{
	out = SupplyCratePickupResult{};
	if ( !activeSupplyCrate_.active || activeSupplyCrate_.remainingSec <= 0.0f ||
		 !playerPos || !( pickupRadius > 0.0f ) )
	{
		return false;
	}
	const float dx = playerPos[0] - activeSupplyCrate_.pos[0];
	const float dy = playerPos[1] - activeSupplyCrate_.pos[1];
	const float dz = playerPos[2] - activeSupplyCrate_.pos[2];
	const float distSq = dx * dx + dy * dy + dz * dz;
	if ( distSq > pickupRadius * pickupRadius )
	{
		return false;
	}
	out.pickedUp = true;
	out.healthBonus = activeSupplyCrate_.healthBonus;
	out.armorBonus = activeSupplyCrate_.armorBonus;
	out.ammoRefillFrac = activeSupplyCrate_.ammoRefillFrac;
	activeSupplyCrate_.active = false;
	activeSupplyCrate_.remainingSec = 0.0f;
	return true;
}

float TransporterEnhancerManager::GetTacticalCooldownRemaining( TacticalTransportAction action, float nowSec ) const
{
	switch ( action )
	{
	case TacticalTransportAction::BeamAutoTurret:
		return std::max( 0.0f, tacticalTurretReadyAtSec_ - nowSec );
	case TacticalTransportAction::BeamSupplyCrate:
		return std::max( 0.0f, tacticalSupplyReadyAtSec_ - nowSec );
	case TacticalTransportAction::SiteToSiteBlink:
		return std::max( 0.0f, tacticalBlinkReadyAtSec_ - nowSec );
	case TacticalTransportAction::None:
	default:
		return 0.0f;
	}
}

int TransporterEnhancerManager::GetReinforcementRequests() const
{
	return reinforcementRequests_;
}

int TransporterEnhancerManager::GetEvacuationCount() const
{
	return evacuationsCompleted_;
}

void TransporterEnhancerManager::SerializeState( std::vector<uint8_t>& out ) const
{
	out.clear();
	WritePod( out, supplyCratesBeamed_ );
	WritePod( out, reinforcementRequests_ );
	WritePod( out, evacuationsCompleted_ );
	const uint32_t nCount = static_cast<uint32_t>( nodes_.size() );
	WritePod( out, nCount );
	for ( const PatternEnhancerNode& n : nodes_ )
	{
		WritePod( out, n );
	}
	const uint32_t zCount = static_cast<uint32_t>( zones_.size() );
	WritePod( out, zCount );
	for ( const InterferenceZoneInfo& z : zones_ )
	{
		WritePod( out, z );
	}
	WritePod( out, supplyCooldownSec_ );
	WritePod( out, reinforcementCooldownSec_ );
	WritePod( out, evacuateCooldownSec_ );
	const uint8_t turretActive = tacticalTurret_.active ? 1u : 0u;
	WritePod( out, turretActive );
	WritePod( out, tacticalTurret_.pos );
	WritePod( out, tacticalTurret_.yawDeg );
	WritePod( out, tacticalTurret_.remainingSec );
	WritePod( out, tacticalTurret_.fireTimerSec );
	WritePod( out, tacticalTurret_.nextFireTimeSec );
	const uint8_t crateActive = activeSupplyCrate_.active ? 1u : 0u;
	WritePod( out, crateActive );
	WritePod( out, activeSupplyCrate_.pos );
	WritePod( out, activeSupplyCrate_.remainingSec );
	WritePod( out, activeSupplyCrate_.healthBonus );
	WritePod( out, activeSupplyCrate_.armorBonus );
	WritePod( out, activeSupplyCrate_.ammoRefillFrac );
	WritePod( out, tacticalTurretReadyAtSec_ );
	WritePod( out, tacticalSupplyReadyAtSec_ );
	WritePod( out, tacticalBlinkReadyAtSec_ );
}

bool TransporterEnhancerManager::DeserializeState( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	int crates = 0;
	int reinf = 0;
	int evac = 0;
	uint32_t nCount = 0;
	if ( !ReadPod( in, off, crates ) || !ReadPod( in, off, reinf ) || !ReadPod( in, off, evac ) ||
		 !ReadPod( in, off, nCount ) || nCount > 64u )
	{
		return false;
	}
	std::vector<PatternEnhancerNode> nodes;
	nodes.reserve( nCount );
	for ( uint32_t i = 0; i < nCount; ++i )
	{
		PatternEnhancerNode n;
		if ( !ReadPod( in, off, n ) )
		{
			return false;
		}
		nodes.push_back( n );
	}
	uint32_t zCount = 0;
	if ( !ReadPod( in, off, zCount ) || zCount > 4096u )
	{
		return false;
	}
	std::vector<InterferenceZoneInfo> zones;
	zones.reserve( zCount );
	for ( uint32_t i = 0; i < zCount; ++i )
	{
		InterferenceZoneInfo z;
		if ( !ReadPod( in, off, z ) )
		{
			return false;
		}
		zones.push_back( z );
	}

	float nextSupplyCd = 0.0f;
	float nextReinfCd = 0.0f;
	float nextEvacCd = 0.0f;
	TacticalTurretState nextTurret{};
	nextTurret.remainingSec = 0.0f;
	ActiveSupplyCrate nextCrate{};
	float nextTurretReady = -1e9f;
	float nextSupplyReady = -1e9f;
	float nextBlinkReady = -1e9f;

	if ( off < in.size() )
	{
		uint8_t turretActive = 0;
		uint8_t crateActive = 0;
		if ( !ReadPod( in, off, nextSupplyCd ) ||
			 !ReadPod( in, off, nextReinfCd ) ||
			 !ReadPod( in, off, nextEvacCd ) ||
			 !ReadPod( in, off, turretActive ) ||
			 !ReadPod( in, off, nextTurret.pos ) ||
			 !ReadPod( in, off, nextTurret.yawDeg ) ||
			 !ReadPod( in, off, nextTurret.remainingSec ) ||
			 !ReadPod( in, off, nextTurret.fireTimerSec ) ||
			 !ReadPod( in, off, nextTurret.nextFireTimeSec ) ||
			 !ReadPod( in, off, crateActive ) ||
			 !ReadPod( in, off, nextCrate.pos ) ||
			 !ReadPod( in, off, nextCrate.remainingSec ) ||
			 !ReadPod( in, off, nextCrate.healthBonus ) ||
			 !ReadPod( in, off, nextCrate.armorBonus ) ||
			 !ReadPod( in, off, nextCrate.ammoRefillFrac ) ||
			 !ReadPod( in, off, nextTurretReady ) ||
			 !ReadPod( in, off, nextSupplyReady ) ||
			 !ReadPod( in, off, nextBlinkReady ) )
		{
			return false;
		}
		nextTurret.active = ( turretActive != 0u );
		nextCrate.active = ( crateActive != 0u );
	}

	supplyCratesBeamed_ = crates;
	reinforcementRequests_ = reinf;
	evacuationsCompleted_ = evac;
	nodes_ = std::move( nodes );
	zones_ = std::move( zones );
	supplyCooldownSec_ = nextSupplyCd;
	reinforcementCooldownSec_ = nextReinfCd;
	evacuateCooldownSec_ = nextEvacCd;
	tacticalTurret_ = nextTurret;
	activeSupplyCrate_ = nextCrate;
	tacticalTurretReadyAtSec_ = nextTurretReady;
	tacticalSupplyReadyAtSec_ = nextSupplyReady;
	tacticalBlinkReadyAtSec_ = nextBlinkReady;
	return true;
}

void TransporterEnhancerManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveInteger( &supplyCratesBeamed_ );
	arc.ArchiveInteger( &reinforcementRequests_ );
	arc.ArchiveInteger( &evacuationsCompleted_ );
	int nCount = static_cast<int>( nodes_.size() );
	arc.ArchiveInteger( &nCount );
	if ( arc.Loading() )
	{
		nCount = std::clamp( nCount, 0, 16 );
		nodes_.resize( static_cast<size_t>( nCount ) );
	}
	for ( int i = 0; i < nCount; ++i )
	{
		PatternEnhancerNode& n = nodes_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &n.id );
		arc.ArchiveInteger( &n.entNum );
		arc.ArchiveFloat( &n.origin[0] );
		arc.ArchiveFloat( &n.origin[1] );
		arc.ArchiveFloat( &n.origin[2] );
		arc.ArchiveBool( &n.active );
	}
	int zCount = static_cast<int>( zones_.size() );
	arc.ArchiveInteger( &zCount );
	if ( arc.Loading() )
	{
		zCount = std::clamp( zCount, 0, 4096 );
		zones_.resize( static_cast<size_t>( zCount ) );
	}
	for ( int i = 0; i < zCount; ++i )
	{
		InterferenceZoneInfo& z = zones_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &z.id );
		for ( int k = 0; k < 3; ++k )
		{
			arc.ArchiveFloat( &z.mins[k] );
			arc.ArchiveFloat( &z.maxs[k] );
		}
		arc.ArchiveBool( &z.active );
	}
	arc.ArchiveFloat( &supplyCooldownSec_ );
	arc.ArchiveFloat( &reinforcementCooldownSec_ );
	arc.ArchiveFloat( &evacuateCooldownSec_ );
	arc.ArchiveBool( &tacticalTurret_.active );
	for ( int k = 0; k < 3; ++k )
	{
		arc.ArchiveFloat( &tacticalTurret_.pos[k] );
	}
	arc.ArchiveFloat( &tacticalTurret_.yawDeg );
	arc.ArchiveFloat( &tacticalTurret_.remainingSec );
	arc.ArchiveFloat( &tacticalTurret_.fireTimerSec );
	arc.ArchiveFloat( &tacticalTurret_.nextFireTimeSec );
	arc.ArchiveBool( &activeSupplyCrate_.active );
	for ( int k = 0; k < 3; ++k )
	{
		arc.ArchiveFloat( &activeSupplyCrate_.pos[k] );
	}
	arc.ArchiveFloat( &activeSupplyCrate_.remainingSec );
	arc.ArchiveFloat( &activeSupplyCrate_.healthBonus );
	arc.ArchiveFloat( &activeSupplyCrate_.armorBonus );
	arc.ArchiveFloat( &activeSupplyCrate_.ammoRefillFrac );
	arc.ArchiveFloat( &tacticalTurretReadyAtSec_ );
	arc.ArchiveFloat( &tacticalSupplyReadyAtSec_ );
	arc.ArchiveFloat( &tacticalBlinkReadyAtSec_ );
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE

static Event EV_Trans_Enable
(
	"enable",
	EV_DEFAULT,
	NULL,
	NULL,
	"Enables transporter interference zone."
);
static Event EV_Trans_Disable
(
	"disable",
	EV_DEFAULT,
	NULL,
	NULL,
	"Disables transporter interference zone."
);
static Event EV_Trans_BeamAction
(
	"beamAction",
	EV_DEFAULT,
	"s",
	"action",
	"Executes pattern enhancer beam action (supply, reinforcement, evacuate)."
);
static Event EV_Trans_InterferencePostSpawn
(
	"interference_postspawn",
	EV_CODEONLY,
	NULL,
	NULL,
	"Registers interference zone bounds after spawnargs are applied."
);

class InterferenceZone : public Trigger
{
public:
	CLASS_PROTOTYPE( InterferenceZone );

	InterferenceZone();
	void PostSpawn( Event* ev );
	void OnEnable( Event* ev );
	void OnDisable( Event* ev );
	virtual void Archive( Archiver& arc );

private:
	bool active_ = true;
};

CLASS_DECLARATION( Trigger, InterferenceZone, "func_interference_zone" )
{
	{ &EV_Trans_InterferencePostSpawn, &InterferenceZone::PostSpawn },
	{ &EV_Trans_Enable,                &InterferenceZone::OnEnable },
	{ &EV_Trans_Disable,               &InterferenceZone::OnDisable },
	{ NULL, NULL }
};

InterferenceZone::InterferenceZone()
{
	if ( LoadingSavegame )
	{
		return;
	}
	setSolidType( SOLID_TRIGGER );
	PostEvent( EV_Trans_InterferencePostSpawn, EV_POSTSPAWN );
}

void InterferenceZone::PostSpawn( Event* )
{
	const float mn[3] = { absmin.x, absmin.y, absmin.z };
	const float mx[3] = { absmax.x, absmax.y, absmax.z };
	hz_sim::TransporterEnhancerManager::Get().RegisterInterferenceZone( entnum, mn, mx, active_ );
}

void InterferenceZone::OnEnable( Event* )
{
	active_ = true;
	hz_sim::TransporterEnhancerManager::Get().SetInterferenceZoneActive( entnum, true );
}

void InterferenceZone::OnDisable( Event* )
{
	active_ = false;
	hz_sim::TransporterEnhancerManager::Get().SetInterferenceZoneActive( entnum, false );
}

void InterferenceZone::Archive( Archiver& arc )
{
	Trigger::Archive( arc );
	arc.ArchiveBool( &active_ );
	if ( arc.Loading() )
	{
		const float mn[3] = { absmin.x, absmin.y, absmin.z };
		const float mx[3] = { absmax.x, absmax.y, absmax.z };
		hz_sim::TransporterEnhancerManager::Get().RegisterInterferenceZone( entnum, mn, mx, active_ );
	}
}

class PatternEnhancer : public ScriptSlave
{
public:
	CLASS_PROTOTYPE( PatternEnhancer );

	PatternEnhancer();
	void OnUse( Event* ev );
	void BeamActionEvent( Event* ev );
	void ResetDeployedState();
	virtual void Archive( Archiver& arc );

private:
	static void ConsumeAllDeployedEnhancers();
	bool deployed_ = false;
};

CLASS_DECLARATION( ScriptSlave, PatternEnhancer, "func_pattern_enhancer" )
{
	{ &EV_Use,              &PatternEnhancer::OnUse },
	{ &EV_Trans_BeamAction, &PatternEnhancer::BeamActionEvent },
	{ NULL, NULL }
};

PatternEnhancer::PatternEnhancer()
{
	if ( LoadingSavegame )
	{
		return;
	}
	setContents( CONTENTS_SOLID | CONTENTS_USABLE );
}

void PatternEnhancer::ResetDeployedState()
{
	deployed_ = false;
	clearCustomShader();
}

void PatternEnhancer::ConsumeAllDeployedEnhancers()
{
	hz_sim::TransporterEnhancerManager::Get().ClearEnhancers();
	for ( gentity_t* ed = active_edicts.next; ed != &active_edicts; ed = ed->next )
	{
		if ( ed->inuse && ed->entity && ed->entity->isSubclassOf( PatternEnhancer ) )
		{
			static_cast<PatternEnhancer*>( ed->entity )->ResetDeployedState();
		}
	}
}

void PatternEnhancer::OnUse( Event* )
{
	auto& tr = hz_sim::TransporterEnhancerManager::Get();
	if ( !deployed_ )
	{
		const float pos[3] = { origin.x, origin.y, origin.z };
		if ( tr.PlaceEnhancer( pos ) > 0 )
		{
			deployed_ = true;
			setCustomShader( "energy: transporter" );
		}
		return;
	}
	if ( tr.IsTriangleValid() && tr.ExecuteBeamAction( hz_sim::EnhancerBeamAction::SupplyCrate ) )
	{
		ConsumeAllDeployedEnhancers();
	}
}

void PatternEnhancer::BeamActionEvent( Event* ev )
{
	if ( ev->NumArgs() < 1 )
	{
		return;
	}
	const str act = ev->GetString( 1 );
	hz_sim::EnhancerBeamAction kind = hz_sim::EnhancerBeamAction::SupplyCrate;
	if ( !stricmp( act.c_str(), "reinforcement" ) )
	{
		kind = hz_sim::EnhancerBeamAction::Reinforcement;
	}
	else if ( !stricmp( act.c_str(), "evacuate" ) )
	{
		kind = hz_sim::EnhancerBeamAction::EvacuateWounded;
	}
	if ( hz_sim::TransporterEnhancerManager::Get().ExecuteBeamAction( kind ) &&
		 kind == hz_sim::EnhancerBeamAction::SupplyCrate )
	{
		ConsumeAllDeployedEnhancers();
	}
}

void PatternEnhancer::Archive( Archiver& arc )
{
	ScriptSlave::Archive( arc );
	arc.ArchiveBool( &deployed_ );
}

#endif // HAZARD_SIM_MODULE
