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
