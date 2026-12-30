/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_BORG_ALCOVE_H
#define HZ_SIM_BORG_ALCOVE_H

#include <cstdint>
#include <vector>

#ifdef HAZARD_SIM_MODULE
#include "entity.h"
#endif

class Archiver;

namespace hz_sim
{

struct BorgAlcoveState
{
	int entNum = -1;
	float origin[3]{};
	float health = 150.0f;
	bool destroyed = false;
};

class BorgAlcoveRegistry
{
public:
	static BorgAlcoveRegistry& Get();

	void Reset();
	void Register( int entNum, const float origin[3] );
	void Unregister( int entNum );
	void SyncState( int entNum, const float origin[3], float health, bool destroyed );
	bool ApplyDamage( int entNum, float damage );
	bool IsDestroyed( int entNum ) const;
	bool HasRegistered( int entNum ) const;
	float GetSyncRadiusScale() const;
	int ActiveCount() const;
	bool HasAlcove( int entNum ) const {
		for ( const auto& a : alcoves_ ) if ( a.entNum == entNum ) return true;
		return false;
	}
	bool Serialize( std::vector<uint8_t>& out ) const;
	bool Deserialize( const uint8_t* data, size_t size );
	void Archive( Archiver& arc );

private:
	std::vector<BorgAlcoveState> alcoves_;
};

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE

class BorgAlcove : public Entity
{
public:
	CLASS_PROTOTYPE( BorgAlcove );

	BorgAlcove();
	~BorgAlcove();

	void Think();
	void DamageEvent( Event* ev );
	void KilledEvent( Event* ev );
	void Archive( Archiver& arc );

private:
	void EnsureRegistered();

	bool registered_ = false;
	bool destroyed_ = false;
	float healRadius_ = 384.0f;
	float healRatePerSec_ = 8.0f;
};

#endif // HAZARD_SIM_MODULE

#endif // HZ_SIM_BORG_ALCOVE_H
