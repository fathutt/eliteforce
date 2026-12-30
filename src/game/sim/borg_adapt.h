/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_BORG_ADAPT_H
#define HZ_SIM_BORG_ADAPT_H

#include <cstdint>
#include <string>
#include <vector>

class Archiver;

namespace hz_sim
{

constexpr int kNumWeaponFreqBands = 8;

struct BorgAdaptationSector
{
	std::string weaponClass;
	int freqBand = 0;
	float origin[3]{};
	float accumDamage = 0.0f;
	int hitCount = 0;
	bool adapted = false;
};

struct BorgAdaptationRecord
{
	std::string weaponClass;
	bool adaptedBands[kNumWeaponFreqBands]{};
	float accumDamage[kNumWeaponFreqBands]{};
	int hitCounts[kNumWeaponFreqBands]{};
};

struct BorgSyncPulse
{
	bool active = false;
	int freqBand = 0;
	float origin[3]{};
	float radius = 1024.0f;
	std::string weaponClass;
};

struct BrokenDroneAdaptation
{
	int entityNum = -1;
	float expireTimeSec = 0.0f;
};

class BorgAdaptationManager
{
public:
	static BorgAdaptationManager& Get();

	void Reset();
	bool IsAdapted( const char* weaponClass, int freqBand ) const;
	bool IsAdaptedAt( const char* weaponClass, int freqBand, const float origin[3] ) const;
	bool IsAdaptedForEntity( int entityNum,
							 const char* weaponClass,
							 int freqBand,
							 const float origin[3],
							 float nowSec ) const;
	void BreakDroneAdaptation( int entityNum, float durationSec = 12.0f, float nowSec = -1.0f );
	bool IsDroneAdaptationBroken( int entityNum, float nowSec ) const;
	void SetCurrentTime( float nowSec );
	float GetCurrentTime() const;
	bool RecordHit( const char* weaponClass,
					int freqBand,
					float damage,
					bool bypassAdaptation,
					const float origin[3] );
	int NextUnadaptedBand( const char* weaponClass, int currentBand ) const;
	int NextUnadaptedBandAt( const char* weaponClass, int currentBand, const float origin[3] ) const;
	float GetSyncRadius() const;
	void SetSyncRadiusScale( float scale );

	bool ConsumeLastSyncPulse( BorgSyncPulse& out );
	void RecordShieldBlocked( const float origin[3], int freqBand );
	bool ConsumeShieldAdaptedWarn();
	bool HasShieldAdaptedWarn() const;

	bool Serialize( std::vector<uint8_t>& out ) const;
	bool Deserialize( const uint8_t* data, size_t size );
	void Archive( Archiver& arc );

private:
	std::vector<BorgAdaptationRecord> records_;
	std::vector<BorgAdaptationSector> sectors_;
	std::vector<BrokenDroneAdaptation> brokenDrones_;
	BorgSyncPulse lastSyncPulse_;
	bool shieldAdaptedWarn_ = false;
	float syncRadiusBase_ = 1024.0f;
	float syncRadiusScale_ = 1.0f;
	float currentTimeSec_ = 0.0f;
};

bool IsAdaptationBypassWeapon( const char* weaponClass, int meansOfDeath );

} // namespace hz_sim

#endif // HZ_SIM_BORG_ADAPT_H
