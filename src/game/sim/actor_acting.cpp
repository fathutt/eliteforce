/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "actor_acting.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "archive.h"
#endif

namespace hz_sim
{

ActorActingManager& ActorActingManager::Get()
{
	static ActorActingManager instance;
	return instance;
}

uint32_t ActorActingManager::InferFacialProfileFlags( const char* nameOrModel )
{
	if ( !nameOrModel ) return FACIAL_PROFILE_NONE;
	std::string low;
	for ( const unsigned char* p = reinterpret_cast<const unsigned char*>( nameOrModel ); *p; ++p )
	{
		low.push_back( static_cast<char>( std::tolower( *p ) ) );
	}
	uint32_t flags = FACIAL_PROFILE_NONE;
	if ( low.find( "tuvok" ) != std::string::npos || low.find( "vulcan" ) != std::string::npos )
	{
		flags |= FACIAL_PROFILE_VULCAN_BROW;
	}
	if ( low.find( "picard" ) != std::string::npos || low.find( "janeway" ) != std::string::npos ||
		 low.find( "korban" ) != std::string::npos || low.find( "klingon" ) != std::string::npos )
	{
		flags |= FACIAL_PROFILE_STERN_SQUINT;
	}
	if ( low.find( "chell" ) != std::string::npos || low.find( "barclay" ) != std::string::npos ||
		 low.find( "neelix" ) != std::string::npos || low.find( "telsia" ) != std::string::npos )
	{
		flags |= FACIAL_PROFILE_EXPRESSIVE;
	}
	return flags;
}

void ActorActingManager::Reset()
{
	actors_.clear();
}

void ActorActingManager::AutoBindHubHandIk()
{
#ifdef HAZARD_SIM_MODULE
	for ( size_t i = 0; i < actors_.size(); ++i )
	{
		if ( actors_[i].actingPose != ActingPoseKind::ConsoleWork )
		{
			continue;
		}
		const int entNum = actors_[i].entNum;
		if ( entNum < 0 || entNum >= MAX_GENTITIES )
		{
			continue;
		}
		const gentity_t* ge = &g_entities[entNum];
		if ( !ge->inuse || !ge->entity || ge->entity->deadflag || !ge->entity->isSubclassOf( Actor ) )
		{
			continue;
		}
		const Actor* actor = static_cast<const Actor*>( ge->entity );
		Vector fwd, left;
		actor->angles.AngleVectors( &fwd, &left, nullptr );

		// Default reach onto a waist-high LCARS terminal in front of the actor (right hand = -left).
		const Vector rightOffset = left * -5.0f;
		const Vector chestStart = actor->origin + Vector( 0.0f, 0.0f, 44.0f ) + rightOffset;
		const Vector defaultPos = actor->origin + fwd * 28.0f + Vector( 0.0f, 0.0f, 42.0f ) + rightOffset;
		float hitPos[3] = { defaultPos.x, defaultPos.y, defaultPos.z };
		float surfaceNormal[3] = { -fwd.x * 0.5f, -fwd.y * 0.5f, 0.866f };

		vec3_t start = { chestStart.x, chestStart.y, chestStart.z };
		vec3_t endFwd = {
			chestStart.x + fwd.x * 48.0f,
			chestStart.y + fwd.y * 48.0f,
			chestStart.z + fwd.z * 48.0f - 4.0f
		};
		trace_t tr{};
		gi.trace( &tr, start, vec3_origin, vec3_origin, endFwd, entNum, MASK_SOLID, qfalse );
		if ( tr.fraction >= 1.0f || tr.startsolid || tr.allsolid )
		{
			// Retry angled downward to catch freestanding sloped bridge/engineering consoles.
			vec3_t endLow = {
				chestStart.x + fwd.x * 48.0f,
				chestStart.y + fwd.y * 48.0f,
				chestStart.z - 18.0f
			};
			gi.trace( &tr, start, vec3_origin, vec3_origin, endLow, entNum, MASK_SOLID, qfalse );
		}
		if ( tr.fraction < 1.0f && !tr.startsolid && !tr.allsolid )
		{
			hitPos[0] = tr.endpos[0] + tr.plane.normal[0] * 1.5f;
			hitPos[1] = tr.endpos[1] + tr.plane.normal[1] * 1.5f;
			hitPos[2] = tr.endpos[2] + tr.plane.normal[2] * 1.5f;
			if ( VectorLength( tr.plane.normal ) > 0.1f )
			{
				surfaceNormal[0] = tr.plane.normal[0];
				surfaceNormal[1] = tr.plane.normal[1];
				surfaceNormal[2] = tr.plane.normal[2];
			}
		}

		SetHandIkTarget( entNum, 1, hitPos, surfaceNormal, 2.4f );
	}
#endif
}

ActorActingState& ActorActingManager::FindOrCreate( int entNum )
{
	for ( ActorActingState& a : actors_ )
	{
		if ( a.entNum == entNum ) return a;
	}
	ActorActingState a;
	a.entNum = entNum;
	actors_.push_back( a );
	return actors_.back();
}

void ActorActingManager::SetActingPose( int entNum, ActingPoseKind pose )
{
	if ( entNum < 0 ) return;
	FindOrCreate( entNum ).actingPose = pose;
}

void ActorActingManager::SetEmotion( int entNum, uint8_t emotionTag, float weight )
{
	if ( entNum < 0 ) return;
	ActorActingState& a = FindOrCreate( entNum );
	a.emotionTag = emotionTag;
	a.emotionWeight = std::clamp( weight, 0.0f, 1.0f );
}

void ActorActingManager::SetFacialProfileFlags( int entNum, uint32_t flags )
{
	if ( entNum < 0 ) return;
	FindOrCreate( entNum ).facialProfileFlags = flags;
}

void ActorActingManager::SetHandIkTarget( int entNum,
										  uint8_t side,
										  const float worldPos[3],
										  const float worldNormal[3],
										  float lcarsTapRateHz )
{
	if ( entNum < 0 || !worldPos ) return;
	ActorActingState& a = FindOrCreate( entNum );
	a.hasHandIk = true;
	a.handIkSide = std::min<uint8_t>( side, 2 );
	std::memcpy( a.handIkWorldPos, worldPos, sizeof( a.handIkWorldPos ) );
	if ( worldNormal )
	{
		std::memcpy( a.handIkWorldNormal, worldNormal, sizeof( a.handIkWorldNormal ) );
	}
	a.lcarsTapRateHz = std::clamp( lcarsTapRateHz, 0.0f, 10.0f );
}

void ActorActingManager::ClearHandIkTarget( int entNum )
{
	for ( ActorActingState& a : actors_ )
	{
		if ( a.entNum == entNum )
		{
			a.hasHandIk = false;
			a.lcarsTapRateHz = 0.0f;
			return;
		}
	}
}

void ActorActingManager::SetGazeOverride( int entNum, const float worldPos[3] )
{
	if ( entNum < 0 || !worldPos ) return;
	ActorActingState& a = FindOrCreate( entNum );
	a.hasGazeOverride = true;
	std::memcpy( a.gazeWorldPos, worldPos, sizeof( a.gazeWorldPos ) );
}

void ActorActingManager::ClearGazeOverride( int entNum )
{
	for ( ActorActingState& a : actors_ )
	{
		if ( a.entNum == entNum )
		{
			a.hasGazeOverride = false;
			return;
		}
	}
}

void ActorActingManager::RemoveActor( int entNum )
{
	actors_.erase(
		std::remove_if( actors_.begin(), actors_.end(),
						[entNum]( const ActorActingState& a ) { return a.entNum == entNum; } ),
		actors_.end() );
}

const ActorActingState* ActorActingManager::FindActor( int entNum ) const
{
	for ( const ActorActingState& a : actors_ )
	{
		if ( a.entNum == entNum ) return &a;
	}
	return nullptr;
}

void ActorActingManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int count = static_cast<int>( actors_.size() );
	arc.ArchiveInteger( &count );
	if ( arc.Loading() )
	{
		count = std::clamp( count, 0, 1024 );
		actors_.resize( static_cast<size_t>( count ) );
	}
	for ( int i = 0; i < count; ++i )
	{
		ActorActingState& a = actors_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &a.entNum );
		int pose = static_cast<int>( a.actingPose );
		arc.ArchiveInteger( &pose );
		if ( arc.Loading() ) a.actingPose = static_cast<ActingPoseKind>( std::clamp( pose, 0, 6 ) );
		int emo = static_cast<int>( a.emotionTag );
		arc.ArchiveInteger( &emo );
		if ( arc.Loading() ) a.emotionTag = static_cast<uint8_t>( std::clamp( emo, 0, 16 ) );
		arc.ArchiveFloat( &a.emotionWeight );
		int flags = static_cast<int>( a.facialProfileFlags );
		arc.ArchiveInteger( &flags );
		if ( arc.Loading() ) a.facialProfileFlags = static_cast<uint32_t>( flags );
		arc.ArchiveBool( &a.hasHandIk );
		int side = static_cast<int>( a.handIkSide );
		arc.ArchiveInteger( &side );
		if ( arc.Loading() ) a.handIkSide = static_cast<uint8_t>( std::clamp( side, 0, 2 ) );
		for ( int c = 0; c < 3; ++c )
		{
			arc.ArchiveFloat( &a.handIkWorldPos[c] );
			arc.ArchiveFloat( &a.handIkWorldNormal[c] );
			arc.ArchiveFloat( &a.gazeWorldPos[c] );
		}
		arc.ArchiveFloat( &a.lcarsTapRateHz );
		arc.ArchiveBool( &a.hasGazeOverride );
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim
