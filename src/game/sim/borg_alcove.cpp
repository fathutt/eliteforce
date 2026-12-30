/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "borg_alcove.h"

#include <algorithm>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "archive.h"
#include "armor.h"
#endif

namespace hz_sim
{
namespace
{

void WriteBytes( std::vector<uint8_t>& out, const void* ptr, size_t n )
{
	const auto* bytes = static_cast<const uint8_t*>( ptr );
	out.insert( out.end(), bytes, bytes + n );
}

bool ReadBytes( const uint8_t* data, size_t size, size_t& offset, void* dst, size_t n )
{
	if ( offset + n > size )
	{
		return false;
	}
	std::memcpy( dst, data + offset, n );
	offset += n;
	return true;
}

} // namespace

BorgAlcoveRegistry& BorgAlcoveRegistry::Get()
{
	static BorgAlcoveRegistry instance;
	return instance;
}

void BorgAlcoveRegistry::Reset()
{
	alcoves_.clear();
}

void BorgAlcoveRegistry::Register( int entNum, const float origin[3] )
{
	for ( BorgAlcoveState& a : alcoves_ )
	{
		if ( a.entNum == entNum )
		{
			if ( origin )
			{
				a.origin[0] = origin[0];
				a.origin[1] = origin[1];
				a.origin[2] = origin[2];
			}
			return;
		}
	}
	BorgAlcoveState st;
	st.entNum = entNum;
	st.health = 150.0f;
	st.destroyed = false;
	if ( origin )
	{
		st.origin[0] = origin[0];
		st.origin[1] = origin[1];
		st.origin[2] = origin[2];
	}
	alcoves_.push_back( st );
}

void BorgAlcoveRegistry::Unregister( int entNum )
{
	alcoves_.erase(
		std::remove_if( alcoves_.begin(), alcoves_.end(),
						[entNum]( const BorgAlcoveState& a ) { return a.entNum == entNum; } ),
		alcoves_.end() );
}

void BorgAlcoveRegistry::SyncState( int entNum, const float origin[3], float health, bool destroyed )
{
	Register( entNum, origin );
	for ( BorgAlcoveState& a : alcoves_ )
	{
		if ( a.entNum == entNum )
		{
			a.health = std::max( 0.0f, health );
			a.destroyed = destroyed || ( a.health <= 0.0f );
			return;
		}
	}
}

bool BorgAlcoveRegistry::ApplyDamage( int entNum, float damage )
{
	if ( !( damage > 0.0f ) )
	{
		return false;
	}
	for ( BorgAlcoveState& a : alcoves_ )
	{
		if ( a.entNum == entNum && !a.destroyed )
		{
			a.health -= damage;
			if ( a.health <= 0.0f )
			{
				a.health = 0.0f;
				a.destroyed = true;
				return true;
			}
			return false;
		}
	}
	return false;
}

bool BorgAlcoveRegistry::IsDestroyed( int entNum ) const
{
	for ( const BorgAlcoveState& a : alcoves_ )
	{
		if ( a.entNum == entNum )
		{
			return a.destroyed;
		}
	}
	return false;
}

bool BorgAlcoveRegistry::HasRegistered( int entNum ) const
{
	for ( const BorgAlcoveState& a : alcoves_ )
	{
		if ( a.entNum == entNum )
		{
			return true;
		}
	}
	return false;
}

float BorgAlcoveRegistry::GetSyncRadiusScale() const
{
	for ( const BorgAlcoveState& a : alcoves_ )
	{
		if ( a.destroyed )
		{
			return 0.5f;
		}
	}
	return 1.0f;
}

int BorgAlcoveRegistry::ActiveCount() const
{
	int count = 0;
	for ( const BorgAlcoveState& a : alcoves_ )
	{
		if ( !a.destroyed )
		{
			++count;
		}
	}
	return count;
}

bool BorgAlcoveRegistry::Serialize( std::vector<uint8_t>& out ) const
{
	out.clear();
	const int32_t count = static_cast<int32_t>( alcoves_.size() );
	WriteBytes( out, &count, sizeof( int32_t ) );
	for ( const BorgAlcoveState& a : alcoves_ )
	{
		const int32_t ent = static_cast<int32_t>( a.entNum );
		const uint8_t dead = a.destroyed ? 1u : 0u;
		WriteBytes( out, &ent, sizeof( int32_t ) );
		WriteBytes( out, a.origin, sizeof( float ) * 3 );
		WriteBytes( out, &a.health, sizeof( float ) );
		WriteBytes( out, &dead, sizeof( uint8_t ) );
	}
	return true;
}

bool BorgAlcoveRegistry::Deserialize( const uint8_t* data, size_t size )
{
	if ( !data )
	{
		return false;
	}
	size_t offset = 0;
	int32_t count = 0;
	if ( !ReadBytes( data, size, offset, &count, sizeof( int32_t ) ) || count < 0 || count > 4096 )
	{
		return false;
	}
	std::vector<BorgAlcoveState> loaded;
	loaded.reserve( static_cast<size_t>( count ) );
	for ( int32_t i = 0; i < count; ++i )
	{
		BorgAlcoveState a;
		int32_t ent = -1;
		uint8_t dead = 0;
		if ( !ReadBytes( data, size, offset, &ent, sizeof( int32_t ) ) ||
			 !ReadBytes( data, size, offset, a.origin, sizeof( float ) * 3 ) ||
			 !ReadBytes( data, size, offset, &a.health, sizeof( float ) ) ||
			 !ReadBytes( data, size, offset, &dead, sizeof( uint8_t ) ) )
		{
			return false;
		}
		a.entNum = ent;
		a.destroyed = ( dead != 0u );
		loaded.push_back( a );
	}
	alcoves_ = std::move( loaded );
	return true;
}

void BorgAlcoveRegistry::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int count = static_cast<int>( alcoves_.size() );
	arc.ArchiveInteger( &count );
	if ( arc.Loading() )
	{
		alcoves_.clear();
		if ( count > 0 && count < 4096 )
		{
			alcoves_.resize( static_cast<size_t>( count ) );
		}
		else
		{
			count = 0;
		}
	}
	for ( int i = 0; i < count; ++i )
	{
		BorgAlcoveState& a = alcoves_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &a.entNum );
		arc.ArchiveFloat( &a.origin[0] );
		arc.ArchiveFloat( &a.origin[1] );
		arc.ArchiveFloat( &a.origin[2] );
		arc.ArchiveFloat( &a.health );
		arc.ArchiveBool( &a.destroyed );
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE

namespace
{

bool IsBorgActor( Actor* act )
{
	if ( !act )
	{
		return false;
	}
	if ( act->FindBaseArmor() && act->FindBaseArmor()->isSubclassOf( AdaptiveArmor ) )
	{
		return true;
	}
	const char* mdl = act->model.c_str();
	if ( !mdl )
	{
		return false;
	}
	return strstr( mdl, "borg" ) != nullptr || strstr( mdl, "Borg" ) != nullptr;
}

} // namespace

CLASS_DECLARATION( Entity, BorgAlcove, "func_borg_alcove" )
{
	{ &EV_Damage, &BorgAlcove::DamageEvent },
	{ &EV_Killed, &BorgAlcove::KilledEvent },
	{ NULL, NULL }
};

BorgAlcove::BorgAlcove()
{
	if ( LoadingSavegame )
	{
		return;
	}
	health = 150.0f;
	max_health = 150.0f;
	takedamage = DAMAGE_YES;
	setMoveType( MOVETYPE_NONE );
	setSolidType( SOLID_BBOX );
	setContents( CONTENTS_SOLID | CONTENTS_BODY );
	setSize( Vector( -24.0f, -24.0f, 0.0f ), Vector( 24.0f, 24.0f, 96.0f ) );
	turnThinkOn();
}

BorgAlcove::~BorgAlcove()
{
	if ( registered_ )
	{
		hz_sim::BorgAlcoveRegistry::Get().Unregister( entnum );
	}
}

void BorgAlcove::EnsureRegistered()
{
	if ( !registered_ && entnum >= 0 )
	{
		const float org[3] = { origin.x, origin.y, origin.z };
		hz_sim::BorgAlcoveRegistry::Get().Register( entnum, org );
		hz_sim::BorgAlcoveRegistry::Get().SyncState( entnum, org, health, destroyed_ );
		registered_ = true;
	}
}

void BorgAlcove::Think()
{
	EnsureRegistered();

	if ( destroyed_ || health <= 0.0f )
	{
		return;
	}

	const float dt = level.frametime > 0.0f ? level.frametime : 0.05f;
	const float healAmt = healRatePerSec_ * dt;

	Entity* ent = findradius( NULL, origin, healRadius_ );
	while ( ent )
	{
		if ( !ent->deadflag && ent->isSubclassOf( Actor ) )
		{
			Actor* act = static_cast<Actor*>( ent );
			if ( act->actortype == IS_ENEMY && IsBorgActor( act ) && act->health < act->max_health )
			{
				act->AddHealth( healAmt, act->max_health );
			}
		}
		ent = findradius( ent, origin, healRadius_ );
	}
}

void BorgAlcove::DamageEvent( Event* ev )
{
	EnsureRegistered();
	if ( destroyed_ )
	{
		return;
	}
	Entity::DamageEvent( ev );
	const float org[3] = { origin.x, origin.y, origin.z };
	hz_sim::BorgAlcoveRegistry::Get().SyncState( entnum, org, health, health <= 0.0f );
}

void BorgAlcove::KilledEvent( Event* ev )
{
	EnsureRegistered();
	if ( destroyed_ )
	{
		return;
	}
	destroyed_ = true;
	health = 0.0f;
	takedamage = DAMAGE_NO;
	setSolidType( SOLID_NOT );
	turnThinkOff();

	const float org[3] = { origin.x, origin.y, origin.z };
	hz_sim::BorgAlcoveRegistry::Get().SyncState( entnum, org, 0.0f, true );

	Entity* attacker = ( ev && ev->NumArgs() >= 1 ) ? ev->GetEntity( 1 ) : nullptr;
	if ( Target() && strlen( Target() ) > 0 )
	{
		Entity* targetEnt = nullptr;
		while ( ( targetEnt = G_FindTarget( targetEnt, Target() ) ) != nullptr )
		{
			Event* actEv = new Event( EV_Activate );
			actEv->AddEntity( attacker );
			targetEnt->PostEvent( actEv, 0.0f );
		}
	}
	BroadcastSound( SOUND_RADIUS, SOUNDTYPE_EXPLOSION );
}

void BorgAlcove::Archive( Archiver& arc )
{
	Entity::Archive( arc );
	arc.ArchiveBool( &registered_ );
	arc.ArchiveBool( &destroyed_ );
	arc.ArchiveFloat( &healRadius_ );
	arc.ArchiveFloat( &healRatePerSec_ );
}

#endif // HAZARD_SIM_MODULE
