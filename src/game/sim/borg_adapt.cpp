/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "borg_adapt.h"
#include "borg_alcove.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "archive.h"
#include "holodeck_sim.h"
#include "sim_shared.h"
#endif

namespace hz_sim
{
namespace
{

constexpr int kModSuicide = 2;
constexpr int kModFalling = 8;
constexpr int kModExplosion = 10;
constexpr int kModBullet = 28;
constexpr int kModFastBullet = 29;
constexpr int kModVortex = 33;
constexpr int kModSmallExplosion = 58;
constexpr int kModMelee = 64;
constexpr int kModKlingonMelee = 66;

#ifdef HAZARD_SIM_MODULE
static_assert( kModSuicide == MOD_SUICIDE );
static_assert( kModFalling == MOD_FALLING );
static_assert( kModExplosion == MOD_EXPLOSION );
static_assert( kModBullet == MOD_BULLET );
static_assert( kModFastBullet == MOD_FAST_BULLET );
static_assert( kModVortex == MOD_VORTEX );
static_assert( kModSmallExplosion == MOD_SMALL_EXPLOSION );
static_assert( kModMelee == MOD_MELEE );
static_assert( kModKlingonMelee == MOD_KLINGON_MELEE );
#endif

std::string ToLowerAscii( const char* s )
{
	std::string out;
	if ( !s )
	{
		return out;
	}
	while ( *s )
	{
		out.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( *s ) ) ) );
		++s;
	}
	return out;
}

bool WithinRadius( const float a[3], const float b[3], float radius )
{
	const float dx = a[0] - b[0];
	const float dy = a[1] - b[1];
	const float dz = a[2] - b[2];
	return ( dx * dx + dy * dy + dz * dz ) <= ( radius * radius );
}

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

void WriteString( std::vector<uint8_t>& out, const std::string& s )
{
	const uint32_t len = static_cast<uint32_t>( s.size() );
	WriteBytes( out, &len, sizeof( uint32_t ) );
	if ( len > 0 )
	{
		WriteBytes( out, s.data(), len );
	}
}

bool ReadString( const uint8_t* data, size_t size, size_t& offset, std::string& s )
{
	uint32_t len = 0;
	if ( !ReadBytes( data, size, offset, &len, sizeof( uint32_t ) ) || len > 4096 )
	{
		return false;
	}
	s.resize( len );
	if ( len > 0 && !ReadBytes( data, size, offset, s.data(), len ) )
	{
		return false;
	}
	return true;
}

} // namespace

BorgAdaptationManager& BorgAdaptationManager::Get()
{
	static BorgAdaptationManager instance;
	return instance;
}

void BorgAdaptationManager::Reset()
{
	records_.clear();
	sectors_.clear();
	brokenDrones_.clear();
	lastSyncPulse_ = BorgSyncPulse{};
	shieldAdaptedWarn_ = false;
	syncRadiusBase_ = 1024.0f;
	syncRadiusScale_ = 1.0f;
	currentTimeSec_ = 0.0f;
}

bool BorgAdaptationManager::IsAdapted( const char* weaponClass, int freqBand ) const
{
	if ( !weaponClass || freqBand < 0 || freqBand >= kNumWeaponFreqBands )
	{
		return false;
	}
	const std::string key = ToLowerAscii( weaponClass );
	for ( const BorgAdaptationRecord& rec : records_ )
	{
		if ( ToLowerAscii( rec.weaponClass.c_str() ) == key )
		{
			return rec.adaptedBands[freqBand];
		}
	}
	return false;
}

bool BorgAdaptationManager::IsAdaptedAt( const char* weaponClass, int freqBand, const float origin[3] ) const
{
	if ( !weaponClass || freqBand < 0 || freqBand >= kNumWeaponFreqBands )
	{
		return false;
	}
	if ( !origin )
	{
		return IsAdapted( weaponClass, freqBand );
	}
	const std::string key = ToLowerAscii( weaponClass );
	const float syncRadius = GetSyncRadius();
	for ( const BorgAdaptationSector& sec : sectors_ )
	{
		if ( sec.adapted && sec.freqBand == freqBand &&
			 ToLowerAscii( sec.weaponClass.c_str() ) == key &&
			 WithinRadius( origin, sec.origin, syncRadius ) )
		{
			return true;
		}
	}
	return false;
}

bool BorgAdaptationManager::IsAdaptedForEntity( int entityNum,
												const char* weaponClass,
												int freqBand,
												const float origin[3],
												float nowSec ) const
{
	if ( entityNum >= 0 && IsDroneAdaptationBroken( entityNum, nowSec ) )
	{
		return false;
	}
	return IsAdaptedAt( weaponClass, freqBand, origin );
}

void BorgAdaptationManager::BreakDroneAdaptation( int entityNum, float durationSec, float nowSec )
{
	if ( entityNum < 0 || !( durationSec > 0.0f ) )
	{
		return;
	}
	float baseTime = currentTimeSec_;
	if ( nowSec >= 0.0f && !std::isnan( nowSec ) )
	{
		baseTime = nowSec;
		currentTimeSec_ = std::max( currentTimeSec_, nowSec );
	}
#ifdef HAZARD_SIM_MODULE
	else
	{
		baseTime = level.time;
		currentTimeSec_ = level.time;
	}
#endif
	const float expire = baseTime + durationSec;
	for ( BrokenDroneAdaptation& entry : brokenDrones_ )
	{
		if ( entry.entityNum == entityNum )
		{
			entry.expireTimeSec = std::max( entry.expireTimeSec, expire );
			return;
		}
	}
	brokenDrones_.push_back( BrokenDroneAdaptation{ entityNum, expire } );
}

bool BorgAdaptationManager::IsDroneAdaptationBroken( int entityNum, float nowSec ) const
{
	if ( entityNum < 0 || std::isnan( nowSec ) )
	{
		return false;
	}
	for ( const BrokenDroneAdaptation& entry : brokenDrones_ )
	{
		if ( entry.entityNum == entityNum )
		{
			return nowSec < entry.expireTimeSec;
		}
	}
	return false;
}

void BorgAdaptationManager::SetCurrentTime( float nowSec )
{
	if ( !std::isnan( nowSec ) && nowSec >= 0.0f )
	{
		currentTimeSec_ = nowSec;
	}
}

float BorgAdaptationManager::GetCurrentTime() const
{
	return currentTimeSec_;
}

bool BorgAdaptationManager::RecordHit( const char* weaponClass,
									   int freqBand,
									   float damage,
									   bool bypassAdaptation,
									   const float origin[3] )
{
	if ( bypassAdaptation || !weaponClass || freqBand < 0 || freqBand >= kNumWeaponFreqBands )
	{
		return false;
	}

	const float hitPos[3] = {
		origin ? origin[0] : 0.0f,
		origin ? origin[1] : 0.0f,
		origin ? origin[2] : 0.0f,
	};
	const std::string key = ToLowerAscii( weaponClass );
	const float syncRadius = GetSyncRadius();

	// Find or create summary record (for global/weapon queries).
	BorgAdaptationRecord* target = nullptr;
	for ( BorgAdaptationRecord& rec : records_ )
	{
		if ( ToLowerAscii( rec.weaponClass.c_str() ) == key )
		{
			target = &rec;
			break;
		}
	}
	if ( !target )
	{
		records_.push_back( BorgAdaptationRecord{ weaponClass } );
		target = &records_.back();
	}

	// Find matching spatial sector within current Collective sync radius.
	BorgAdaptationSector* sector = nullptr;
	for ( BorgAdaptationSector& sec : sectors_ )
	{
		if ( sec.freqBand == freqBand &&
			 ToLowerAscii( sec.weaponClass.c_str() ) == key &&
			 WithinRadius( hitPos, sec.origin, syncRadius ) )
		{
			sector = &sec;
			break;
		}
	}
	if ( !sector )
	{
		BorgAdaptationSector sec;
		sec.weaponClass = weaponClass;
		sec.freqBand = freqBand;
		sec.origin[0] = hitPos[0];
		sec.origin[1] = hitPos[1];
		sec.origin[2] = hitPos[2];
		sectors_.push_back( sec );
		sector = &sectors_.back();
	}

	if ( sector->adapted )
	{
		shieldAdaptedWarn_ = true;
		return true;
	}

	const float clampedDmg = std::max( 0.0f, damage );
	sector->accumDamage += clampedDmg;
	sector->hitCount += 1;
	target->accumDamage[freqBand] = std::max( target->accumDamage[freqBand], sector->accumDamage );
	target->hitCounts[freqBand] = std::max( target->hitCounts[freqBand], sector->hitCount );

	if ( sector->accumDamage >= 120.0f || sector->hitCount >= 4 )
	{
		sector->adapted = true;
		target->adaptedBands[freqBand] = true;

		lastSyncPulse_.active = true;
		lastSyncPulse_.freqBand = freqBand;
		lastSyncPulse_.origin[0] = hitPos[0];
		lastSyncPulse_.origin[1] = hitPos[1];
		lastSyncPulse_.origin[2] = hitPos[2];
		lastSyncPulse_.radius = syncRadius;
		lastSyncPulse_.weaponClass = weaponClass;
		return true;
	}
	return false;
}

int BorgAdaptationManager::NextUnadaptedBand( const char* weaponClass, int currentBand ) const
{
	const int start = ( currentBand >= 0 && currentBand < kNumWeaponFreqBands ) ? currentBand : 0;
	for ( int step = 1; step <= kNumWeaponFreqBands; ++step )
	{
		const int cand = ( start + step ) % kNumWeaponFreqBands;
		if ( !IsAdapted( weaponClass, cand ) )
		{
			return cand;
		}
	}
	return ( start + 1 ) % kNumWeaponFreqBands;
}

int BorgAdaptationManager::NextUnadaptedBandAt( const char* weaponClass, int currentBand, const float origin[3] ) const
{
	const int start = ( currentBand >= 0 && currentBand < kNumWeaponFreqBands ) ? currentBand : 0;
	for ( int step = 1; step <= kNumWeaponFreqBands; ++step )
	{
		const int cand = ( start + step ) % kNumWeaponFreqBands;
		if ( !IsAdaptedAt( weaponClass, cand, origin ) )
		{
			return cand;
		}
	}
	return ( start + 1 ) % kNumWeaponFreqBands;
}

float BorgAdaptationManager::GetSyncRadius() const
{
	return syncRadiusBase_ * syncRadiusScale_ * BorgAlcoveRegistry::Get().GetSyncRadiusScale();
}

void BorgAdaptationManager::SetSyncRadiusScale( float scale )
{
	syncRadiusScale_ = std::max( 0.1f, scale );
}

bool BorgAdaptationManager::ConsumeLastSyncPulse( BorgSyncPulse& out )
{
	if ( !lastSyncPulse_.active )
	{
		return false;
	}
	out = lastSyncPulse_;
	lastSyncPulse_.active = false;
	return true;
}

void BorgAdaptationManager::RecordShieldBlocked( const float origin[3], int freqBand )
{
	(void)origin;
	(void)freqBand;
	shieldAdaptedWarn_ = true;
}

bool BorgAdaptationManager::ConsumeShieldAdaptedWarn()
{
	const bool was = shieldAdaptedWarn_;
	shieldAdaptedWarn_ = false;
	return was;
}

bool BorgAdaptationManager::HasShieldAdaptedWarn() const
{
	return shieldAdaptedWarn_;
}

bool BorgAdaptationManager::Serialize( std::vector<uint8_t>& out ) const
{
	out.clear();
	WriteBytes( out, &syncRadiusBase_, sizeof( float ) );
	WriteBytes( out, &syncRadiusScale_, sizeof( float ) );
	const uint8_t warnByte = shieldAdaptedWarn_ ? 1u : 0u;
	WriteBytes( out, &warnByte, sizeof( uint8_t ) );

	const int32_t recCount = static_cast<int32_t>( records_.size() );
	WriteBytes( out, &recCount, sizeof( int32_t ) );
	for ( const BorgAdaptationRecord& rec : records_ )
	{
		WriteString( out, rec.weaponClass );
		for ( int b = 0; b < kNumWeaponFreqBands; ++b )
		{
			const uint8_t ad = rec.adaptedBands[b] ? 1u : 0u;
			WriteBytes( out, &ad, sizeof( uint8_t ) );
			WriteBytes( out, &rec.accumDamage[b], sizeof( float ) );
			const int32_t hc = static_cast<int32_t>( rec.hitCounts[b] );
			WriteBytes( out, &hc, sizeof( int32_t ) );
		}
	}

	const int32_t secCount = static_cast<int32_t>( sectors_.size() );
	WriteBytes( out, &secCount, sizeof( int32_t ) );
	for ( const BorgAdaptationSector& sec : sectors_ )
	{
		WriteString( out, sec.weaponClass );
		const int32_t band = static_cast<int32_t>( sec.freqBand );
		const int32_t hc = static_cast<int32_t>( sec.hitCount );
		const uint8_t ad = sec.adapted ? 1u : 0u;
		WriteBytes( out, &band, sizeof( int32_t ) );
		WriteBytes( out, sec.origin, sizeof( float ) * 3 );
		WriteBytes( out, &sec.accumDamage, sizeof( float ) );
		WriteBytes( out, &hc, sizeof( int32_t ) );
		WriteBytes( out, &ad, sizeof( uint8_t ) );
	}

	WriteBytes( out, &currentTimeSec_, sizeof( float ) );
	const int32_t bdCount = static_cast<int32_t>( brokenDrones_.size() );
	WriteBytes( out, &bdCount, sizeof( int32_t ) );
	for ( const BrokenDroneAdaptation& bd : brokenDrones_ )
	{
		const int32_t entNum = static_cast<int32_t>( bd.entityNum );
		WriteBytes( out, &entNum, sizeof( int32_t ) );
		WriteBytes( out, &bd.expireTimeSec, sizeof( float ) );
	}
	return true;
}

bool BorgAdaptationManager::Deserialize( const uint8_t* data, size_t size )
{
	if ( !data )
	{
		return false;
	}
	size_t offset = 0;
	float base = 1024.0f;
	float scale = 1.0f;
	uint8_t warnByte = 0;
	int32_t recCount = 0;
	if ( !ReadBytes( data, size, offset, &base, sizeof( float ) ) ||
		 !ReadBytes( data, size, offset, &scale, sizeof( float ) ) ||
		 !ReadBytes( data, size, offset, &warnByte, sizeof( uint8_t ) ) ||
		 !ReadBytes( data, size, offset, &recCount, sizeof( int32_t ) ) ||
		 recCount < 0 || recCount > 1024 )
	{
		return false;
	}

	std::vector<BorgAdaptationRecord> recs;
	recs.reserve( static_cast<size_t>( recCount ) );
	for ( int32_t i = 0; i < recCount; ++i )
	{
		BorgAdaptationRecord rec;
		if ( !ReadString( data, size, offset, rec.weaponClass ) )
		{
			return false;
		}
		for ( int b = 0; b < kNumWeaponFreqBands; ++b )
		{
			uint8_t ad = 0;
			int32_t hc = 0;
			if ( !ReadBytes( data, size, offset, &ad, sizeof( uint8_t ) ) ||
				 !ReadBytes( data, size, offset, &rec.accumDamage[b], sizeof( float ) ) ||
				 !ReadBytes( data, size, offset, &hc, sizeof( int32_t ) ) )
			{
				return false;
			}
			rec.adaptedBands[b] = ( ad != 0u );
			rec.hitCounts[b] = hc;
		}
		recs.push_back( std::move( rec ) );
	}

	int32_t secCount = 0;
	if ( !ReadBytes( data, size, offset, &secCount, sizeof( int32_t ) ) || secCount < 0 || secCount > 4096 )
	{
		return false;
	}
	std::vector<BorgAdaptationSector> secs;
	secs.reserve( static_cast<size_t>( secCount ) );
	for ( int32_t i = 0; i < secCount; ++i )
	{
		BorgAdaptationSector sec;
		int32_t band = 0;
		int32_t hc = 0;
		uint8_t ad = 0;
		if ( !ReadString( data, size, offset, sec.weaponClass ) ||
			 !ReadBytes( data, size, offset, &band, sizeof( int32_t ) ) ||
			 !ReadBytes( data, size, offset, sec.origin, sizeof( float ) * 3 ) ||
			 !ReadBytes( data, size, offset, &sec.accumDamage, sizeof( float ) ) ||
			 !ReadBytes( data, size, offset, &hc, sizeof( int32_t ) ) ||
			 !ReadBytes( data, size, offset, &ad, sizeof( uint8_t ) ) )
		{
			return false;
		}
		sec.freqBand = band;
		sec.hitCount = hc;
		sec.adapted = ( ad != 0u );
		secs.push_back( std::move( sec ) );
	}

	float savedTimeSec = 0.0f;
	std::vector<BrokenDroneAdaptation> broken;
	if ( offset < size )
	{
		int32_t bdCount = 0;
		if ( !ReadBytes( data, size, offset, &savedTimeSec, sizeof( float ) ) ||
			 !ReadBytes( data, size, offset, &bdCount, sizeof( int32_t ) ) ||
			 bdCount < 0 || bdCount > 1024 )
		{
			return false;
		}
		broken.reserve( static_cast<size_t>( bdCount ) );
		for ( int32_t i = 0; i < bdCount; ++i )
		{
			int32_t entNum = -1;
			float expSec = 0.0f;
			if ( !ReadBytes( data, size, offset, &entNum, sizeof( int32_t ) ) ||
				 !ReadBytes( data, size, offset, &expSec, sizeof( float ) ) )
			{
				return false;
			}
			broken.push_back( BrokenDroneAdaptation{ entNum, expSec } );
		}
	}

	syncRadiusBase_ = base;
	syncRadiusScale_ = scale;
	shieldAdaptedWarn_ = ( warnByte != 0u );
	records_ = std::move( recs );
	sectors_ = std::move( secs );
	brokenDrones_ = std::move( broken );
	currentTimeSec_ = savedTimeSec;
	lastSyncPulse_ = BorgSyncPulse{};
	return true;
}

void BorgAdaptationManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveFloat( &syncRadiusBase_ );
	arc.ArchiveFloat( &syncRadiusScale_ );
	arc.ArchiveBool( &shieldAdaptedWarn_ );

	int recCount = static_cast<int>( records_.size() );
	arc.ArchiveInteger( &recCount );
	if ( arc.Loading() )
	{
		records_.clear();
		if ( recCount > 0 && recCount < 1024 )
		{
			records_.resize( static_cast<size_t>( recCount ) );
		}
		else
		{
			recCount = 0;
		}
	}
	for ( int i = 0; i < recCount; ++i )
	{
		BorgAdaptationRecord& rec = records_[static_cast<size_t>( i )];
		str wname( rec.weaponClass.c_str() );
		arc.ArchiveString( &wname );
		if ( arc.Loading() )
		{
			rec.weaponClass = wname.c_str();
		}
		for ( int b = 0; b < kNumWeaponFreqBands; ++b )
		{
			arc.ArchiveBool( &rec.adaptedBands[b] );
			arc.ArchiveFloat( &rec.accumDamage[b] );
			arc.ArchiveInteger( &rec.hitCounts[b] );
		}
	}

	int secCount = static_cast<int>( sectors_.size() );
	arc.ArchiveInteger( &secCount );
	if ( arc.Loading() )
	{
		sectors_.clear();
		if ( secCount > 0 && secCount < 4096 )
		{
			sectors_.resize( static_cast<size_t>( secCount ) );
		}
		else
		{
			secCount = 0;
		}
	}
	for ( int i = 0; i < secCount; ++i )
	{
		BorgAdaptationSector& sec = sectors_[static_cast<size_t>( i )];
		str wname( sec.weaponClass.c_str() );
		arc.ArchiveString( &wname );
		if ( arc.Loading() )
		{
			sec.weaponClass = wname.c_str();
		}
		arc.ArchiveInteger( &sec.freqBand );
		arc.ArchiveFloat( &sec.origin[0] );
		arc.ArchiveFloat( &sec.origin[1] );
		arc.ArchiveFloat( &sec.origin[2] );
		arc.ArchiveFloat( &sec.accumDamage );
		arc.ArchiveInteger( &sec.hitCount );
		arc.ArchiveBool( &sec.adapted );
	}
	if ( arc.Saving() || level.loadingSavegameVersion >= 13 )
	{
		arc.ArchiveFloat( &currentTimeSec_ );
		int bdCount = static_cast<int>( brokenDrones_.size() );
		arc.ArchiveInteger( &bdCount );
		if ( arc.Loading() )
		{
			brokenDrones_.clear();
			if ( bdCount > 0 && bdCount < 1024 )
			{
				brokenDrones_.resize( static_cast<size_t>( bdCount ) );
			}
			else
			{
				bdCount = 0;
			}
		}
		for ( int i = 0; i < bdCount; ++i )
		{
			BrokenDroneAdaptation& bd = brokenDrones_[static_cast<size_t>( i )];
			arc.ArchiveInteger( &bd.entityNum );
			arc.ArchiveFloat( &bd.expireTimeSec );
		}
	}
	else if ( arc.Loading() )
	{
		brokenDrones_.clear();
		currentTimeSec_ = 0.0f;
	}
	if ( arc.Loading() )
	{
		lastSyncPulse_ = BorgSyncPulse{};
	}
#else
	(void)arc;
#endif
}

bool IsAdaptationBypassWeapon( const char* weaponClass, int meansOfDeath )
{
#ifdef HAZARD_SIM_MODULE
	if ( HolodeckSimManager::Get().GetMode() == HolodeckMode::CombatTraining )
	{
		return true;
	}
#endif
	switch ( meansOfDeath )
	{
	case kModMelee:
	case kModKlingonMelee:
	case kModBullet:
	case kModFastBullet:
	case kModExplosion:
	case kModSmallExplosion:
	case kModFalling:
	case kModVortex:
	case kModSuicide:
		return true;
	default:
		break;
	}

	if ( !weaponClass )
	{
		return false;
	}
	const std::string lower = ToLowerAscii( weaponClass );
	return lower == "batleth" ||
		   lower == "klingonbatleth" ||
		   lower == "federationsniperrifle" ||
		   lower.find( "batleth" ) != std::string::npos ||
		   lower.find( "sniper" ) != std::string::npos;
}

} // namespace hz_sim
