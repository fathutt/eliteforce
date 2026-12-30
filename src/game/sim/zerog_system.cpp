/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "zerog_system.h"
#include "eps_grid.h"
#include "hull_breach.h"
#include "ship_deck_graph.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "archive.h"
#include "campaign_mechanics.h"
#include "entity.h"
#include "player.h"
#include "scriptslave.h"
#include "trigger.h"
#endif

namespace hz_sim
{
namespace
{

bool PointInBox( const float p[3], const float mins[3], const float maxs[3] )
{
	return p[0] >= mins[0] && p[0] <= maxs[0] &&
		   p[1] >= mins[1] && p[1] <= maxs[1] &&
		   p[2] >= mins[2] && p[2] <= maxs[2];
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

ZeroGSystem& ZeroGSystem::Get()
{
	static ZeroGSystem instance;
	return instance;
}

void ZeroGSystem::NormalizeOrUp( const float in[3], float out[3] )
{
	if ( !out ) return;
	if ( !in )
	{
		out[0] = 0.0f; out[1] = 0.0f; out[2] = 1.0f;
		return;
	}
	const float len = std::sqrt( in[0] * in[0] + in[1] * in[1] + in[2] * in[2] );
	if ( len < 1e-4f )
	{
		out[0] = 0.0f; out[1] = 0.0f; out[2] = 1.0f;
		return;
	}
	out[0] = in[0] / len;
	out[1] = in[1] / len;
	out[2] = in[2] / len;
}

void ZeroGSystem::BuildUpAlignmentQuat( const float magNormal[3], float outQuat[4] )
{
	if ( !outQuat ) return;
	float n[3];
	NormalizeOrUp( magNormal, n );
	// Use atan2(horizLen, n.z) to avoid 1+dot cancellation and premature X/Y axis flips near (0,0,-1).
	const float horizLen = std::hypot( n[0], n[1] );
	if ( horizLen <= 1e-6f )
	{
		if ( n[2] >= 0.0f )
		{
			outQuat[0] = 0.0f; outQuat[1] = 0.0f; outQuat[2] = 0.0f; outQuat[3] = 1.0f;
		}
		else
		{
			outQuat[0] = 1.0f; outQuat[1] = 0.0f; outQuat[2] = 0.0f; outQuat[3] = 0.0f;
		}
		return;
	}
	const float halfAngle = 0.5f * std::atan2( horizLen, n[2] );
	const float s = std::sin( halfAngle ) / horizLen;
	const float c = std::cos( halfAngle );
	outQuat[0] = -n[1] * s;
	outQuat[1] =  n[0] * s;
	outQuat[2] =  0.0f;
	outQuat[3] =  c;
}

void ZeroGSystem::RotateVecByQuat( const float q[4], const float v[3], float out[3] )
{
	if ( !q || !v || !out ) return;
	// v' = v + 2 * cross(q.xyz, cross(q.xyz, v) + q.w * v)
	const float tx = 2.0f * ( q[1] * v[2] - q[2] * v[1] );
	const float ty = 2.0f * ( q[2] * v[0] - q[0] * v[2] );
	const float tz = 2.0f * ( q[0] * v[1] - q[1] * v[0] );
	out[0] = v[0] + q[3] * tx + ( q[1] * tz - q[2] * ty );
	out[1] = v[1] + q[3] * ty + ( q[2] * tx - q[0] * tz );
	out[2] = v[2] + q[3] * tz + ( q[0] * ty - q[1] * tx );
}

void ZeroGSystem::ComputeMagBasis( const float magNormal[3],
								   const float viewAnglesDeg[3],
								   float outFwd[3],
								   float outLeft[3],
								   float outUp[3] )
{
	constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
	const float pitch = ( viewAnglesDeg ? viewAnglesDeg[0] : 0.0f ) * kDegToRad;
	const float yaw   = ( viewAnglesDeg ? viewAnglesDeg[1] : 0.0f ) * kDegToRad;
	const float cp = std::cos( pitch ), sp = std::sin( pitch );
	const float cy = std::cos( yaw ),   sy = std::sin( yaw );
	// Local tangent frame before aligning +Z onto magNormal (+left convention).
	const float localFwd[3]  = { cp * cy, cp * sy, -sp };
	const float localLeft[3] = { -sy, cy, 0.0f };
	const float localUp[3]   = { 0.0f, 0.0f, 1.0f };
	float q[4];
	BuildUpAlignmentQuat( magNormal, q );
	if ( outFwd )  RotateVecByQuat( q, localFwd, outFwd );
	if ( outLeft ) RotateVecByQuat( q, localLeft, outLeft );
	if ( outUp )   RotateVecByQuat( q, localUp, outUp );
}

void ZeroGSystem::ComputeMagEyePos( const float origin[3],
									const float magNormal[3],
									float viewheight,
									float outEye[3] )
{
	if ( !origin || !outEye ) return;
	float n[3];
	NormalizeOrUp( magNormal, n );
	outEye[0] = origin[0] + n[0] * viewheight;
	outEye[1] = origin[1] + n[1] * viewheight;
	outEye[2] = origin[2] + n[2] * viewheight;
}

void ZeroGSystem::ProjectWishOntoPlane( const float wishVel[3],
										const float planeNormal[3],
										float outVel[3] )
{
	if ( !wishVel || !outVel ) return;
	float n[3];
	NormalizeOrUp( planeNormal, n );
	const float d = wishVel[0] * n[0] + wishVel[1] * n[1] + wishVel[2] * n[2];
	outVel[0] = wishVel[0] - n[0] * d;
	outVel[1] = wishVel[1] - n[1] * d;
	outVel[2] = wishVel[2] - n[2] * d;
}

void ZeroGSystem::Reset()
{
	globalZeroG_ = false;
	globalVacuum_ = false;
	zones_.clear();
	generators_.clear();
	hazards_.clear();
	tempOutages_.clear();
	playerState_ = PlayerZeroGState{};
	tacticalMove_ = TacticalMoveState{};
}

ZeroGZoneBox* ZeroGSystem::FindZone( int zoneId )
{
	for ( ZeroGZoneBox& z : zones_ )
	{
		if ( z.zoneId == zoneId )
		{
			return &z;
		}
	}
	return nullptr;
}

const ZeroGZoneBox* ZeroGSystem::FindZone( int zoneId ) const
{
	for ( const ZeroGZoneBox& z : zones_ )
	{
		if ( z.zoneId == zoneId )
		{
			return &z;
		}
	}
	return nullptr;
}

void ZeroGSystem::RegisterZone( int zoneId, const float mins[3], const float maxs[3], bool gravityEnabled, bool inVacuum, bool active )
{
	ZeroGZoneBox* existing = FindZone( zoneId );
	ZeroGZoneBox& z = existing ? *existing : zones_.emplace_back();
	z.zoneId = zoneId;
	z.hasBounds = ( mins != nullptr && maxs != nullptr );
	if ( z.hasBounds )
	{
		z.mins[0] = std::min( mins[0], maxs[0] );
		z.mins[1] = std::min( mins[1], maxs[1] );
		z.mins[2] = std::min( mins[2], maxs[2] );
		z.maxs[0] = std::max( mins[0], maxs[0] );
		z.maxs[1] = std::max( mins[1], maxs[1] );
		z.maxs[2] = std::max( mins[2], maxs[2] );
	}
	z.gravityEnabled = gravityEnabled;
	z.inVacuum = inVacuum;
	z.active = active;
}

void ZeroGSystem::TriggerTemporaryGravityFailure( int sectorId, const float mins[3], const float maxs[3], float durationSec )
{
	const int zoneId = kCrisisGravityZoneBase + std::max( 0, sectorId );
	const float clampedSec = std::clamp( durationSec, 12.0f, 18.0f );
	RegisterZone( zoneId, mins, maxs, false, false, true );
	for ( TempGravityOutage& o : tempOutages_ )
	{
		if ( o.zoneId == zoneId )
		{
			o.sectorId = sectorId;
			o.remainingSec = std::max( o.remainingSec, clampedSec );
			return;
		}
	}
	TempGravityOutage outage;
	outage.zoneId = zoneId;
	outage.sectorId = sectorId;
	outage.remainingSec = clampedSec;
	tempOutages_.push_back( outage );
}

void ZeroGSystem::Tick( float dt )
{
	if ( dt <= 0.0f || tempOutages_.empty() )
	{
		return;
	}
	for ( size_t i = 0; i < tempOutages_.size(); )
	{
		TempGravityOutage& o = tempOutages_[i];
		o.remainingSec -= dt;
		if ( o.remainingSec <= 0.0f )
		{
			SetZoneGravity( o.zoneId, true );
			SetZoneActive( o.zoneId, false );
			ShipDeckGraph::Get().SetSectorGravity( o.sectorId, true );
			tempOutages_.erase( tempOutages_.begin() + static_cast<ptrdiff_t>( i ) );
		}
		else
		{
			++i;
		}
	}
}

void ZeroGSystem::SetZoneActive( int zoneId, bool active )
{
	if ( ZeroGZoneBox* z = FindZone( zoneId ) )
	{
		z->active = active;
	}
}

void ZeroGSystem::SetZoneGravity( int zoneId, bool enabled )
{
	if ( zoneId <= 0 )
	{
		globalZeroG_ = !enabled;
		return;
	}
	ZeroGZoneBox* z = FindZone( zoneId );
	if ( !z )
	{
		ZeroGZoneBox box;
		box.zoneId = zoneId;
		box.hasBounds = false;
		box.gravityEnabled = enabled;
		box.inVacuum = globalVacuum_;
		box.active = true;
		zones_.push_back( box );
		globalZeroG_ = !enabled;
		return;
	}
	z->gravityEnabled = enabled;
	if ( !z->hasBounds )
	{
		globalZeroG_ = !enabled;
	}
}

void ZeroGSystem::SetZoneVacuum( int zoneId, bool inVacuum )
{
	if ( zoneId <= 0 )
	{
		globalVacuum_ = inVacuum;
		return;
	}
	ZeroGZoneBox* z = FindZone( zoneId );
	if ( !z )
	{
		ZeroGZoneBox box;
		box.zoneId = zoneId;
		box.hasBounds = false;
		box.gravityEnabled = !globalZeroG_;
		box.inVacuum = inVacuum;
		box.active = true;
		zones_.push_back( box );
		globalVacuum_ = inVacuum;
		return;
	}
	z->inVacuum = inVacuum;
	if ( !z->hasBounds )
	{
		globalVacuum_ = inVacuum;
	}
}

bool ZeroGSystem::IsZoneZeroG( int zoneId ) const
{
	bool epsActive = EpsGridManager::Get().IsEpsGridEnabled();
#ifdef HAZARD_SIM_MODULE
	const auto& cm = CampaignMechanicsManager::Get();
	if ( !cm.ActiveMap().empty() && !cm.ActiveSpec().hasEpsGrid )
	{
		epsActive = false;
	}
#endif
	if ( epsActive && !EpsGridManager::Get().IsGravityPowered() )
	{
		return true;
	}
	if ( const ZeroGZoneBox* z = FindZone( zoneId ) )
	{
		return z->active && !z->gravityEnabled;
	}
	return globalZeroG_;
}

bool ZeroGSystem::IsZoneVacuum( int zoneId ) const
{
	if ( const ZeroGZoneBox* z = FindZone( zoneId ) )
	{
		return z->active && z->inVacuum;
	}
	return globalVacuum_;
}

bool ZeroGSystem::IsPointInZeroG( const float origin[3] ) const
{
	bool epsActive = EpsGridManager::Get().IsEpsGridEnabled();
#ifdef HAZARD_SIM_MODULE
	const auto& cm = CampaignMechanicsManager::Get();
	if ( !cm.ActiveMap().empty() && !cm.ActiveSpec().hasEpsGrid )
	{
		epsActive = false;
	}
#endif
	if ( ( epsActive && !EpsGridManager::Get().IsGravityPowered() ) || globalZeroG_ )
	{
		return true;
	}
	if ( !origin )
	{
		return false;
	}
	for ( const ZeroGZoneBox& z : zones_ )
	{
		if ( z.active && z.hasBounds && !z.gravityEnabled && PointInBox( origin, z.mins, z.maxs ) )
		{
			return true;
		}
	}
	return false;
}

bool ZeroGSystem::IsPointInVacuum( const float origin[3] ) const
{
	if ( globalVacuum_ )
	{
		return true;
	}
	if ( !origin )
	{
		return false;
	}
	for ( const ZeroGZoneBox& z : zones_ )
	{
		if ( z.active && z.hasBounds && z.inVacuum && PointInBox( origin, z.mins, z.maxs ) )
		{
			return true;
		}
	}
	for ( const BreachHazardSphere& h : hazards_ )
	{
		if ( !h.active )
		{
			continue;
		}
		const float dx = origin[0] - h.origin[0];
		const float dy = origin[1] - h.origin[1];
		const float dz = origin[2] - h.origin[2];
		if ( dx * dx + dy * dy + dz * dz <= h.radius * h.radius )
		{
			return true;
		}
	}
	return false;
}

void ZeroGSystem::SyncGeneratorToZone( const GravityGeneratorState& gen )
{
	const bool gravOn = gen.enabled && !gen.damaged;
	SetZoneGravity( gen.zoneId, gravOn );
}

void ZeroGSystem::RegisterGravityGenerator( int id, const float origin[3], int zoneId, bool enabled, float maxHealth )
{
	for ( GravityGeneratorState& g : generators_ )
	{
		if ( g.id == id )
		{
			g.zoneId = zoneId;
			if ( origin )
			{
				g.origin[0] = origin[0];
				g.origin[1] = origin[1];
				g.origin[2] = origin[2];
			}
			return;
		}
	}
	GravityGeneratorState st;
	st.id = id;
	st.zoneId = zoneId;
	st.maxHealth = std::max( 1.0f, maxHealth );
	st.health = st.maxHealth;
	st.enabled = enabled;
	if ( origin )
	{
		st.origin[0] = origin[0];
		st.origin[1] = origin[1];
		st.origin[2] = origin[2];
	}
	generators_.push_back( st );
	SyncGeneratorToZone( generators_.back() );
}

void ZeroGSystem::SetGravityGeneratorEnabled( int id, bool enabled )
{
	for ( GravityGeneratorState& g : generators_ )
	{
		if ( g.id == id )
		{
			g.enabled = enabled && !g.damaged;
			SyncGeneratorToZone( g );
			return;
		}
	}
}

bool ZeroGSystem::DamageGravityGenerator( int id, float damage )
{
	if ( damage <= 0.0f )
	{
		return false;
	}
	for ( GravityGeneratorState& g : generators_ )
	{
		if ( g.id == id )
		{
			g.health = std::max( 0.0f, g.health - damage );
			if ( g.health <= 0.0f )
			{
				g.damaged = true;
				g.enabled = false;
				SyncGeneratorToZone( g );
			}
			return g.damaged;
		}
	}
	return false;
}

bool ZeroGSystem::RepairGravityGenerator( int id, float amount )
{
	if ( amount <= 0.0f )
	{
		return false;
	}
	for ( GravityGeneratorState& g : generators_ )
	{
		if ( g.id == id )
		{
			if ( !g.damaged && g.health >= g.maxHealth )
			{
				return false;
			}
			g.health = std::min( g.maxHealth, g.health + amount );
			if ( g.health >= g.maxHealth * 0.5f )
			{
				g.damaged = false;
				g.enabled = true;
				SyncGeneratorToZone( g );
				for ( size_t i = 0; i < tempOutages_.size(); )
				{
					if ( tempOutages_[i].zoneId == g.zoneId || tempOutages_[i].sectorId == g.zoneId )
					{
						SetZoneGravity( tempOutages_[i].zoneId, true );
						SetZoneActive( tempOutages_[i].zoneId, false );
						ShipDeckGraph::Get().SetSectorGravity( tempOutages_[i].sectorId, true );
						tempOutages_.erase( tempOutages_.begin() + static_cast<ptrdiff_t>( i ) );
					}
					else
					{
						++i;
					}
				}
			}
			return true;
		}
	}
	return false;
}

const GravityGeneratorState* ZeroGSystem::GetGravityGenerator( int id ) const
{
	for ( const GravityGeneratorState& g : generators_ )
	{
		if ( g.id == id )
		{
			return &g;
		}
	}
	return nullptr;
}

void ZeroGSystem::UpdatePlayerO2( float& o2Pct, bool inVacuum, float dt ) const
{
	if ( dt <= 0.0f )
	{
		return;
	}
	const float o2EvaMult = std::max(
		0.5f,
		ShipDeckGraph::ComputeAlertEffects( ShipDeckGraph::Get().GetShipAlertMode() ).o2EvaMult );
	if ( inVacuum )
	{
		o2Pct = std::max( 0.0f, o2Pct - ( 3.5f / o2EvaMult ) * dt );
	}
	else
	{
		o2Pct = std::min( 100.0f, o2Pct + ( 15.0f * o2EvaMult ) * dt );
	}
}

void ZeroGSystem::RegisterBreachHazard( int id, const float origin[3], float radius, bool active )
{
	for ( BreachHazardSphere& h : hazards_ )
	{
		if ( h.id == id )
		{
			if ( origin )
			{
				h.origin[0] = origin[0];
				h.origin[1] = origin[1];
				h.origin[2] = origin[2];
			}
			h.radius = radius;
			h.active = active;
			return;
		}
	}
	BreachHazardSphere h;
	h.id = id;
	if ( origin )
	{
		h.origin[0] = origin[0];
		h.origin[1] = origin[1];
		h.origin[2] = origin[2];
	}
	h.radius = radius;
	h.active = active;
	hazards_.push_back( h );
}

void ZeroGSystem::GetActiveBreachHazards( std::vector<BreachHazardSphere>& out ) const
{
	out.clear();
	for ( const BreachHazardSphere& h : hazards_ )
	{
		if ( h.active )
		{
			out.push_back( h );
		}
	}
}

bool ZeroGSystem::ComputeBreachPull( const float pos[3], float outVel[3] ) const
{
	if ( !outVel )
	{
		return false;
	}
	outVel[0] = outVel[1] = outVel[2] = 0.0f;
	if ( !pos )
	{
		return false;
	}
	if ( HullBreachManager::Get().ComputeVacuumPullAt( pos, outVel ) )
	{
		return true;
	}
	bool pulled = false;
	for ( const BreachHazardSphere& h : hazards_ )
	{
		if ( !h.active || h.radius <= 0.0f )
		{
			continue;
		}
		const float dx = h.origin[0] - pos[0];
		const float dy = h.origin[1] - pos[1];
		const float dz = h.origin[2] - pos[2];
		const float distSq = dx * dx + dy * dy + dz * dz;
		if ( distSq <= 1e-4f || distSq > h.radius * h.radius )
		{
			continue;
		}
		const float dist = std::sqrt( distSq );
		const float falloff = 1.0f - ( dist / h.radius );
		const float speed = kDefaultPullStrength * falloff;
		outVel[0] += ( dx / dist ) * speed;
		outVel[1] += ( dy / dist ) * speed;
		outVel[2] += ( dz / dist ) * speed;
		pulled = true;
	}
	return pulled;
}

void ZeroGSystem::ToggleMagLock()
{
	playerState_.magLockPreferred = !playerState_.magLockPreferred;
	if ( !playerState_.magLockPreferred )
	{
		playerState_.magLocked = false;
		if ( playerState_.inZeroG )
		{
			playerState_.mode = ZeroGMode::Eva;
		}
	}
}

void ZeroGSystem::SetMagLockPreferred( bool preferred )
{
	playerState_.magLockPreferred = preferred;
	if ( !preferred )
	{
		playerState_.magLocked = false;
	}
}

bool ZeroGSystem::IsMagLockPreferred() const
{
	return playerState_.magLockPreferred;
}

void ZeroGSystem::SetPlayerHelmetSealed( bool sealed )
{
	playerState_.helmetSealed = sealed;
}

const PlayerZeroGState& ZeroGSystem::GetPlayerState() const
{
	return playerState_;
}

PlayerZeroGState& ZeroGSystem::GetPlayerStateMutable()
{
	return playerState_;
}

bool ZeroGSystem::ComputeMagLeapVelocity( const float start[3], const float target[3], bool gyroEquipped, float outVel[3] ) const
{
	if ( !start || !target || !outVel )
	{
		return false;
	}
	const float dx = target[0] - start[0];
	const float dy = target[1] - start[1];
	const float dz = target[2] - start[2];
	const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
	if ( dist < 1.0f || dist > kMagLeapMaxRange )
	{
		return false;
	}
	const float speed = kMagLeapBaseSpeed * ( gyroEquipped ? 1.25f : 1.0f );
	outVel[0] = ( dx / dist ) * speed;
	outVel[1] = ( dy / dist ) * speed;
	outVel[2] = ( dz / dist ) * speed;
	return true;
}

bool ZeroGSystem::ShouldEntityFloat( const float pos[3], bool hasMagBoots ) const
{
	return IsPointInZeroG( pos ) && !hasMagBoots;
}

bool ZeroGSystem::ShouldSuppressFireOrSmokeAt( const float pos[3] ) const
{
	return IsPointInVacuum( pos );
}

bool ZeroGSystem::TryFieldRepairAt( const float origin[3], float amount, float maxRadius )
{
	if ( !origin || amount <= 0.0f )
	{
		return false;
	}
	if ( HullBreachManager::Get().TryFieldRepairAt( origin, amount, maxRadius ) )
	{
		return true;
	}
	int bestGenId = -1;
	float bestDistSq = maxRadius * maxRadius;
	for ( const GravityGeneratorState& g : generators_ )
	{
		if ( !g.damaged && g.health >= g.maxHealth )
		{
			continue;
		}
		const float dx = origin[0] - g.origin[0];
		const float dy = origin[1] - g.origin[1];
		const float dz = origin[2] - g.origin[2];
		const float d2 = dx * dx + dy * dy + dz * dz;
		if ( d2 <= bestDistSq )
		{
			bestDistSq = d2;
			bestGenId = g.id;
		}
	}
	if ( bestGenId >= 0 && RepairGravityGenerator( bestGenId, amount ) )
	{
		return true;
	}
	return EpsGridManager::Get().TryFieldRepairTerminalAt( origin, amount, maxRadius );
}

namespace
{

void NormalizeDirOrFallback( const float in[3], const float fallback[3], float out[3] )
{
	if ( in )
	{
		const float len = std::sqrt( in[0] * in[0] + in[1] * in[1] + in[2] * in[2] );
		if ( std::isfinite( len ) && len > 1e-4f )
		{
			out[0] = in[0] / len;
			out[1] = in[1] / len;
			out[2] = in[2] / len;
			return;
		}
	}
	if ( fallback )
	{
		const float len = std::sqrt( fallback[0] * fallback[0] + fallback[1] * fallback[1] + fallback[2] * fallback[2] );
		if ( std::isfinite( len ) && len > 1e-4f )
		{
			out[0] = fallback[0] / len;
			out[1] = fallback[1] / len;
			out[2] = fallback[2] / len;
			return;
		}
	}
	out[0] = 1.0f;
	out[1] = 0.0f;
	out[2] = 0.0f;
}

bool CooldownReady( float lastTimeSec, float nowSec, float cooldownSec )
{
	if ( !std::isfinite( nowSec ) )
	{
		return false;
	}
	if ( nowSec < lastTimeSec )
	{
		return true;
	}
	return ( nowSec - lastTimeSec ) >= cooldownSec;
}

} // namespace

bool ZeroGSystem::IsSliding() const
{
	return tacticalMove_.sliding;
}

float ZeroGSystem::GetSlideFrac() const
{
	return tacticalMove_.slideFrac;
}

float ZeroGSystem::GetSlideRollDeg() const
{
	return kSlideMaxRollDeg * tacticalMove_.slideFrac * tacticalMove_.slideRollSign;
}

const TacticalMoveState& ZeroGSystem::GetTacticalMoveState() const
{
	return tacticalMove_;
}

bool ZeroGSystem::StepSlide( bool groundedOrMagLocked,
							 bool wantsCrouch,
							 bool wantsJump,
							 const float surfaceNormal[3],
							 float ioVelocity[3],
							 float dtSec,
							 float* outHullHeight,
							 bool* outJumpCancelled )
{
	if ( outJumpCancelled )
	{
		*outJumpCancelled = false;
	}
	const float dt = std::clamp( std::isfinite( dtSec ) ? dtSec : 0.0f, 0.0f, 0.1f );
	float up[3];
	NormalizeOrUp( surfaceNormal, up );

	float vel[3] = {
		ioVelocity ? ioVelocity[0] : 0.0f,
		ioVelocity ? ioVelocity[1] : 0.0f,
		ioVelocity ? ioVelocity[2] : 0.0f
	};
	const float vn = vel[0] * up[0] + vel[1] * up[1] + vel[2] * up[2];
	const float vt[3] = {
		vel[0] - up[0] * vn,
		vel[1] - up[1] * vn,
		vel[2] - up[2] * vn
	};
	const float horizSpeed = std::sqrt( vt[0] * vt[0] + vt[1] * vt[1] + vt[2] * vt[2] );

	if ( tacticalMove_.sliding )
	{
		if ( wantsJump )
		{
			if ( ioVelocity )
			{
				const float boosted = std::max( horizSpeed, tacticalMove_.slideSpeed ) + kSlideJumpBoostSpeed;
				ioVelocity[0] = up[0] * vn + tacticalMove_.slideDir[0] * boosted;
				ioVelocity[1] = up[1] * vn + tacticalMove_.slideDir[1] * boosted;
				ioVelocity[2] = up[2] * vn + tacticalMove_.slideDir[2] * boosted;
			}
			tacticalMove_.sliding = false;
			tacticalMove_.slideRemainingSec = 0.0f;
			tacticalMove_.slideCooldownSec = kSlideCooldownSec;
			if ( outJumpCancelled )
			{
				*outJumpCancelled = true;
			}
		}
		else if ( !wantsCrouch || !groundedOrMagLocked )
		{
			tacticalMove_.sliding = false;
			tacticalMove_.slideRemainingSec = 0.0f;
			tacticalMove_.slideCooldownSec = kSlideCooldownSec;
		}
		else
		{
			tacticalMove_.slideRemainingSec -= dt;
			tacticalMove_.slideSpeed *= std::exp( -kSlideFrictionDecay * dt );

			float projDir[3];
			ProjectWishOntoPlane( tacticalMove_.slideDir, up, projDir );
			const float dLen = std::sqrt( projDir[0] * projDir[0] + projDir[1] * projDir[1] + projDir[2] * projDir[2] );
			if ( dLen > 1e-4f )
			{
				tacticalMove_.slideDir[0] = projDir[0] / dLen;
				tacticalMove_.slideDir[1] = projDir[1] / dLen;
				tacticalMove_.slideDir[2] = projDir[2] / dLen;
			}
			if ( ioVelocity )
			{
				ioVelocity[0] = up[0] * vn + tacticalMove_.slideDir[0] * tacticalMove_.slideSpeed;
				ioVelocity[1] = up[1] * vn + tacticalMove_.slideDir[1] * tacticalMove_.slideSpeed;
				ioVelocity[2] = up[2] * vn + tacticalMove_.slideDir[2] * tacticalMove_.slideSpeed;
			}
			if ( tacticalMove_.slideRemainingSec <= 0.0f )
			{
				tacticalMove_.sliding = false;
				tacticalMove_.slideRemainingSec = 0.0f;
				tacticalMove_.slideCooldownSec = kSlideCooldownSec;
			}
		}
	}
	else
	{
		tacticalMove_.slideCooldownSec = std::max( 0.0f, tacticalMove_.slideCooldownSec - dt );
		if ( groundedOrMagLocked && wantsCrouch && !wantsJump &&
			 tacticalMove_.slideCooldownSec <= 0.0f &&
			 horizSpeed >= kSlideMinTriggerSpeed )
		{
			tacticalMove_.sliding = true;
			tacticalMove_.slideRemainingSec = kSlideDurationSec;
			tacticalMove_.slideSpeed = std::clamp( horizSpeed * kSlideSpeedMult, kSlideMinSpeed, kSlideMaxSpeed );
			tacticalMove_.slideDir[0] = vt[0] / horizSpeed;
			tacticalMove_.slideDir[1] = vt[1] / horizSpeed;
			tacticalMove_.slideDir[2] = vt[2] / horizSpeed;
			tacticalMove_.slideRollSign = ( vt[1] < -1.0f ) ? -1.0f : 1.0f;
			if ( ioVelocity )
			{
				ioVelocity[0] = up[0] * vn + tacticalMove_.slideDir[0] * tacticalMove_.slideSpeed;
				ioVelocity[1] = up[1] * vn + tacticalMove_.slideDir[1] * tacticalMove_.slideSpeed;
				ioVelocity[2] = up[2] * vn + tacticalMove_.slideDir[2] * tacticalMove_.slideSpeed;
			}
		}
	}

	const float targetFrac = tacticalMove_.sliding ? 1.0f : 0.0f;
	const float blendRate = tacticalMove_.sliding ? 18.0f : 12.0f;
	const float alpha = ( dt > 0.0f ) ? ( 1.0f - std::exp( -blendRate * dt ) ) : 1.0f;
	tacticalMove_.slideFrac += ( targetFrac - tacticalMove_.slideFrac ) * alpha;
	if ( tacticalMove_.slideFrac < 1e-4f )
	{
		tacticalMove_.slideFrac = 0.0f;
	}
	else if ( tacticalMove_.slideFrac > 0.9999f )
	{
		tacticalMove_.slideFrac = 1.0f;
	}

	tacticalMove_.hullHeight = ( tacticalMove_.sliding || wantsCrouch ) ? kSlideHullHeight : 96.0f;
	if ( outHullHeight )
	{
		*outHullHeight = tacticalMove_.hullHeight;
	}
	return tacticalMove_.sliding;
}

bool ZeroGSystem::TryKineticBash( const float eyePos[3],
								  const float aimDir[3],
								  float nowSec,
								  KineticBashResult& out )
{
	out = KineticBashResult{};
	out.triggered = false;
	if ( !CooldownReady( tacticalMove_.lastKineticBashSec, nowSec, kKineticBashCooldownSec ) )
	{
		return false;
	}

	float dir[3];
	NormalizeDirOrFallback( aimDir, nullptr, dir );
	tacticalMove_.lastKineticBashSec = nowSec;

	out.triggered = true;
	out.kinetic = true;
	out.range = kKineticBashRange;
	out.damage = kKineticBashDamage;
	out.knockbackSpeed = kKineticBashKnockback;
	if ( eyePos )
	{
		out.origin[0] = eyePos[0];
		out.origin[1] = eyePos[1];
		out.origin[2] = eyePos[2];
	}
	for ( int i = 0; i < 3; ++i )
	{
		out.dir[i] = dir[i];
		out.impulseVel[i] = dir[i] * kKineticBashKnockback;
	}
	return true;
}

bool ZeroGSystem::TryShieldDischarge( const float playerPos[3],
									  const float aimDir[3],
									  float& armorAmount,
									  bool inOpenEva,
									  float nowSec,
									  ShieldDischargeResult& out )
{
	out = ShieldDischargeResult{};
	out.triggered = false;
	if ( !std::isfinite( armorAmount ) || armorAmount < kShieldDischargeMinArmor )
	{
		return false;
	}
	if ( !CooldownReady( tacticalMove_.lastShieldDischargeSec, nowSec, kShieldDischargeCooldownSec ) )
	{
		return false;
	}

	const float consumed = std::min( armorAmount, kShieldDischargeMaxArmor );
	armorAmount = std::max( 0.0f, armorAmount - consumed );
	tacticalMove_.lastShieldDischargeSec = nowSec;

	out.triggered = true;
	out.armorConsumed = consumed;
	out.radius = 180.0f + 1.2f * consumed;
	out.knockbackSpeed = 260.0f + 2.4f * consumed;
	out.damage = 18.0f + 0.45f * consumed;
	if ( playerPos )
	{
		out.origin[0] = playerPos[0];
		out.origin[1] = playerPos[1];
		out.origin[2] = playerPos[2];
	}
	if ( inOpenEva )
	{
		float dir[3];
		NormalizeDirOrFallback( aimDir, nullptr, dir );
		const float recoilMag = 140.0f + 1.6f * consumed;
		out.evaRecoilVel[0] = -dir[0] * recoilMag;
		out.evaRecoilVel[1] = -dir[1] * recoilMag;
		out.evaRecoilVel[2] = -dir[2] * recoilMag;
	}
	return true;
}

bool ZeroGSystem::TryEvaDash( const float wishDir[3],
							  float outVelocityDelta[3],
							  float nowSec,
							  const float fallbackForward[3] )
{
	if ( outVelocityDelta )
	{
		outVelocityDelta[0] = 0.0f;
		outVelocityDelta[1] = 0.0f;
		outVelocityDelta[2] = 0.0f;
	}
	if ( playerState_.mode != ZeroGMode::EvaFreeFloat )
	{
		return false;
	}
	if ( !CooldownReady( tacticalMove_.lastEvaDashSec, nowSec, kEvaDashCooldownSec ) )
	{
		return false;
	}

	float dir[3];
	NormalizeDirOrFallback( wishDir, fallbackForward, dir );
	tacticalMove_.lastEvaDashSec = nowSec;
	if ( outVelocityDelta )
	{
		outVelocityDelta[0] = dir[0] * kEvaDashSpeed;
		outVelocityDelta[1] = dir[1] * kEvaDashSpeed;
		outVelocityDelta[2] = dir[2] * kEvaDashSpeed;
	}
	return true;
}

float ZeroGSystem::ComputeEvaWeaponRecoil( const char* weaponName,
										   const float aimDir[3],
										   float outVelocityDelta[3] ) const
{
	if ( outVelocityDelta )
	{
		outVelocityDelta[0] = 0.0f;
		outVelocityDelta[1] = 0.0f;
		outVelocityDelta[2] = 0.0f;
	}
	if ( playerState_.mode != ZeroGMode::EvaFreeFloat || !weaponName || weaponName[0] == '\0' )
	{
		return 0.0f;
	}

	std::string low;
	for ( const char* p = weaponName; *p != '\0'; ++p )
	{
		low.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( *p ) ) ) );
	}

	float impulse = 0.0f;
	if ( low.find( "photon" ) != std::string::npos ||
		 low.find( "quantum" ) != std::string::npos ||
		 low.find( "launcher" ) != std::string::npos )
	{
		impulse = 165.0f;
	}
	else if ( low.find( "grenade" ) != std::string::npos ||
			  low.find( "mortar" ) != std::string::npos )
	{
		impulse = 135.0f;
	}
	else if ( low.find( "imod" ) != std::string::npos ||
			  low.find( "sniper" ) != std::string::npos ||
			  low.find( "arc" ) != std::string::npos )
	{
		impulse = 115.0f;
	}
	else if ( low.find( "tetryon" ) != std::string::npos )
	{
		impulse = 95.0f;
	}
	else if ( low.find( "compression" ) != std::string::npos ||
			  low.find( "burst" ) != std::string::npos ||
			  low.find( "shotgun" ) != std::string::npos ||
			  low.find( "rifle" ) != std::string::npos ||
			  low.find( "assault" ) != std::string::npos ||
			  low.find( "disruptor" ) != std::string::npos )
	{
		impulse = 72.0f;
	}
	else if ( low.find( "phaser" ) != std::string::npos )
	{
		impulse = 14.0f;
	}
	else if ( low.find( "tricorder" ) != std::string::npos ||
			  low.find( "batleth" ) != std::string::npos ||
			  low.find( "melee" ) != std::string::npos )
	{
		impulse = 0.0f;
	}
	else
	{
		impulse = 18.0f;
	}

	if ( impulse <= 0.0f )
	{
		return 0.0f;
	}

	float dir[3];
	NormalizeDirOrFallback( aimDir, nullptr, dir );
	if ( outVelocityDelta )
	{
		outVelocityDelta[0] = -dir[0] * impulse;
		outVelocityDelta[1] = -dir[1] * impulse;
		outVelocityDelta[2] = -dir[2] * impulse;
	}
	return impulse;
}

bool ZeroGSystem::ApplyEvaWeaponRecoil( const char* weaponName,
										const float aimDir[3],
										float ioVelocity[3] ) const
{
	float delta[3] = { 0.0f, 0.0f, 0.0f };
	const float mag = ComputeEvaWeaponRecoil( weaponName, aimDir, delta );
	if ( mag <= 0.0f )
	{
		return false;
	}
	if ( ioVelocity )
	{
		ioVelocity[0] += delta[0];
		ioVelocity[1] += delta[1];
		ioVelocity[2] += delta[2];
	}
	return true;
}

void ZeroGSystem::SerializeState( std::vector<uint8_t>& out ) const
{
	out.clear();
	WritePod( out, globalZeroG_ );
	WritePod( out, globalVacuum_ );
	WritePod( out, playerState_ );

	const uint32_t zCount = static_cast<uint32_t>( zones_.size() );
	WritePod( out, zCount );
	for ( const ZeroGZoneBox& z : zones_ )
	{
		WritePod( out, z );
	}
	const uint32_t gCount = static_cast<uint32_t>( generators_.size() );
	WritePod( out, gCount );
	for ( const GravityGeneratorState& g : generators_ )
	{
		WritePod( out, g );
	}
	const uint32_t hCount = static_cast<uint32_t>( hazards_.size() );
	WritePod( out, hCount );
	for ( const BreachHazardSphere& h : hazards_ )
	{
		WritePod( out, h );
	}
}

bool ZeroGSystem::DeserializeState( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	bool gZero = false;
	bool gVac = false;
	PlayerZeroGState pst{};
	uint32_t zCount = 0;
	if ( !ReadPod( in, off, gZero ) || !ReadPod( in, off, gVac ) || !ReadPod( in, off, pst ) || !ReadPod( in, off, zCount ) || zCount > 4096u )
	{
		return false;
	}
	std::vector<ZeroGZoneBox> zones;
	zones.reserve( zCount );
	for ( uint32_t i = 0; i < zCount; ++i )
	{
		ZeroGZoneBox z;
		if ( !ReadPod( in, off, z ) )
		{
			return false;
		}
		zones.push_back( z );
	}
	uint32_t gCount = 0;
	if ( !ReadPod( in, off, gCount ) || gCount > 4096u )
	{
		return false;
	}
	std::vector<GravityGeneratorState> gens;
	gens.reserve( gCount );
	for ( uint32_t i = 0; i < gCount; ++i )
	{
		GravityGeneratorState g;
		if ( !ReadPod( in, off, g ) )
		{
			return false;
		}
		gens.push_back( g );
	}
	uint32_t hCount = 0;
	if ( !ReadPod( in, off, hCount ) || hCount > 4096u )
	{
		return false;
	}
	std::vector<BreachHazardSphere> hazards;
	hazards.reserve( hCount );
	for ( uint32_t i = 0; i < hCount; ++i )
	{
		BreachHazardSphere h;
		if ( !ReadPod( in, off, h ) )
		{
			return false;
		}
		hazards.push_back( h );
	}
	globalZeroG_ = gZero;
	globalVacuum_ = gVac;
	playerState_ = pst;
	zones_ = std::move( zones );
	generators_ = std::move( gens );
	hazards_ = std::move( hazards );
	return true;
}

void ZeroGSystem::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveBool( &globalZeroG_ );
	arc.ArchiveBool( &globalVacuum_ );
	int pMode = static_cast<int>( playerState_.mode );
	arc.ArchiveInteger( &pMode );
	arc.ArchiveBool( &playerState_.magLocked );
	arc.ArchiveBool( &playerState_.magLockPreferred );
	arc.ArchiveFloat( &playerState_.o2Pct );
	arc.ArchiveBool( &playerState_.inVacuum );
	arc.ArchiveBool( &playerState_.inZeroG );
	arc.ArchiveBool( &playerState_.helmetSealed );
	arc.ArchiveFloat( &playerState_.magLeapCooldown );
	arc.ArchiveBool( &playerState_.magLeaping );
	arc.ArchiveFloat( &playerState_.o2DamageAccum );
	for ( int c = 0; c < 3; ++c )
	{
		arc.ArchiveFloat( &playerState_.magNormal[c] );
		arc.ArchiveFloat( &playerState_.magLeapTargetNormal[c] );
	}
	arc.ArchiveBool( &playerState_.hasMagLeapTargetNormal );
	if ( arc.Loading() )
	{
		playerState_.mode = static_cast<ZeroGMode>( std::clamp( pMode, 0, 2 ) );
		NormalizeOrUp( playerState_.magNormal, playerState_.magNormal );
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
		ZeroGZoneBox& z = zones_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &z.zoneId );
		for ( int k = 0; k < 3; ++k )
		{
			arc.ArchiveFloat( &z.mins[k] );
			arc.ArchiveFloat( &z.maxs[k] );
		}
		arc.ArchiveBool( &z.hasBounds );
		arc.ArchiveBool( &z.gravityEnabled );
		arc.ArchiveBool( &z.inVacuum );
		arc.ArchiveBool( &z.active );
	}

	int gCount = static_cast<int>( generators_.size() );
	arc.ArchiveInteger( &gCount );
	if ( arc.Loading() )
	{
		gCount = std::clamp( gCount, 0, 4096 );
		generators_.resize( static_cast<size_t>( gCount ) );
	}
	for ( int i = 0; i < gCount; ++i )
	{
		GravityGeneratorState& g = generators_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &g.id );
		arc.ArchiveInteger( &g.zoneId );
		for ( int k = 0; k < 3; ++k )
		{
			arc.ArchiveFloat( &g.origin[k] );
		}
		arc.ArchiveFloat( &g.health );
		arc.ArchiveFloat( &g.maxHealth );
		arc.ArchiveBool( &g.enabled );
		arc.ArchiveBool( &g.damaged );
	}

	int hCount = static_cast<int>( hazards_.size() );
	arc.ArchiveInteger( &hCount );
	if ( arc.Loading() )
	{
		hCount = std::clamp( hCount, 0, 4096 );
		hazards_.resize( static_cast<size_t>( hCount ) );
	}
	for ( int i = 0; i < hCount; ++i )
	{
		BreachHazardSphere& h = hazards_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &h.id );
		for ( int k = 0; k < 3; ++k )
		{
			arc.ArchiveFloat( &h.origin[k] );
		}
		arc.ArchiveFloat( &h.radius );
		arc.ArchiveBool( &h.active );
	}
	if ( arc.Loading() )
	{
		// Reconstruct temporary crisis outage timers without changing savegame layout.
		tempOutages_.clear();
		for ( const ZeroGZoneBox& z : zones_ )
		{
			if ( z.zoneId >= kCrisisGravityZoneBase && z.zoneId < kCrisisGravityZoneBase + 1000 &&
				 z.active && !z.gravityEnabled )
			{
				TempGravityOutage outage;
				outage.zoneId = z.zoneId;
				outage.sectorId = z.zoneId - kCrisisGravityZoneBase;
				outage.remainingSec = 12.0f;
				tempOutages_.push_back( outage );
			}
		}
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE

static Event EV_ZeroG_SetGravityEnabled
(
	"setGravityEnabled",
	EV_DEFAULT,
	"b",
	"enabled",
	"Enables or disables gravity in this zone or generator."
);
static Event EV_ZeroG_SetVacuum
(
	"setVacuum",
	EV_DEFAULT,
	"b",
	"inVacuum",
	"Sets vacuum decompression state for this zone."
);
static Event EV_ZeroG_Repair
(
	"repair",
	EV_DEFAULT,
	"F",
	"amount",
	"Repairs a damaged gravity generator."
);
static Event EV_ZeroG_ZoneId
(
	"zoneId",
	EV_DEFAULT,
	"i",
	"id",
	"Associates a gravity generator with a zero-G zone ID."
);
static Event EV_ZeroG_Enable
(
	"enable",
	EV_DEFAULT,
	NULL,
	NULL,
	"Enables the zero-G zone or gravity generator."
);
static Event EV_ZeroG_Disable
(
	"disable",
	EV_DEFAULT,
	NULL,
	NULL,
	"Disables the zero-G zone or gravity generator."
);
static Event EV_ZeroG_ZonePostSpawn
(
	"zerog_zone_postspawn",
	EV_CODEONLY,
	NULL,
	NULL,
	"Registers zero-G zone bounds after spawnargs are applied."
);
static Event EV_ZeroG_GenPostSpawn
(
	"gravgen_postspawn",
	EV_CODEONLY,
	NULL,
	NULL,
	"Registers gravity generator after spawnargs are applied."
);

class ZeroGZone : public Trigger
{
public:
	CLASS_PROTOTYPE( ZeroGZone );

	ZeroGZone();
	void PostSpawn( Event* ev );
	void SetGravityEnabled( Event* ev );
	void SetVacuum( Event* ev );
	void EnableZone( Event* ev );
	void DisableZone( Event* ev );
	void OnActivate( Event* ev );
	virtual void Archive( Archiver& arc );

private:
	void SyncToSystem();
	bool gravityEnabled_ = false;
	bool inVacuum_ = false;
	bool active_ = true;
	bool hasExplicitVacuum_ = false;
	bool hasExplicitActive_ = false;
};

CLASS_DECLARATION( Trigger, ZeroGZone, "func_zerog_zone" )
{
	{ &EV_ZeroG_ZonePostSpawn,     &ZeroGZone::PostSpawn },
	{ &EV_ZeroG_SetGravityEnabled, &ZeroGZone::SetGravityEnabled },
	{ &EV_ZeroG_SetVacuum,         &ZeroGZone::SetVacuum },
	{ &EV_ZeroG_Enable,            &ZeroGZone::EnableZone },
	{ &EV_ZeroG_Disable,           &ZeroGZone::DisableZone },
	{ &EV_Activate,                &ZeroGZone::OnActivate },
	{ NULL, NULL }
};

ZeroGZone::ZeroGZone()
{
	if ( LoadingSavegame )
	{
		return;
	}
	gravityEnabled_ = false;
	inVacuum_ = false;
	active_ = true;
	setSolidType( SOLID_TRIGGER );
	PostEvent( EV_ZeroG_ZonePostSpawn, EV_POSTSPAWN );
}

void ZeroGZone::PostSpawn( Event* )
{
	if ( !hasExplicitVacuum_ )
	{
		inVacuum_ = ( spawnflags & 1 ) != 0;
	}
	if ( !hasExplicitActive_ )
	{
		active_ = ( spawnflags & 2 ) == 0;
	}
	SyncToSystem();
}

void ZeroGZone::SyncToSystem()
{
	const float mn[3] = { absmin.x, absmin.y, absmin.z };
	const float mx[3] = { absmax.x, absmax.y, absmax.z };
	hz_sim::ZeroGSystem::Get().RegisterZone( entnum, mn, mx, gravityEnabled_, inVacuum_, active_ );
}

void ZeroGZone::SetGravityEnabled( Event* ev )
{
	gravityEnabled_ = ( ev->NumArgs() > 0 ) ? ( ev->GetBoolean( 1 ) != qfalse ) : true;
	SyncToSystem();
}

void ZeroGZone::SetVacuum( Event* ev )
{
	hasExplicitVacuum_ = true;
	inVacuum_ = ( ev->NumArgs() > 0 ) ? ( ev->GetBoolean( 1 ) != qfalse ) : true;
	SyncToSystem();
}

void ZeroGZone::EnableZone( Event* )
{
	hasExplicitActive_ = true;
	active_ = true;
	SyncToSystem();
}

void ZeroGZone::DisableZone( Event* )
{
	hasExplicitActive_ = true;
	active_ = false;
	SyncToSystem();
}

void ZeroGZone::OnActivate( Event* )
{
	active_ = !active_;
	SyncToSystem();
}

void ZeroGZone::Archive( Archiver& arc )
{
	Trigger::Archive( arc );
	arc.ArchiveBool( &gravityEnabled_ );
	arc.ArchiveBool( &inVacuum_ );
	arc.ArchiveBool( &active_ );
	if ( arc.Loading() )
	{
		SyncToSystem();
	}
}

class GravityGenerator : public ScriptSlave
{
public:
	CLASS_PROTOTYPE( GravityGenerator );

	GravityGenerator();
	void PostSpawn( Event* ev );
	void SetGravityEnabled( Event* ev );
	void SetZoneId( Event* ev );
	void EnableGen( Event* ev );
	void DisableGen( Event* ev );
	void RepairEvent( Event* ev );
	void OnUse( Event* ev );
	void OnActivate( Event* ev );
	void OnDamage( Event* ev );
	void OnKilled( Event* ev );
	virtual void Archive( Archiver& arc );

private:
	int zoneId_ = 0;
	bool enabled_ = true;
};

CLASS_DECLARATION( ScriptSlave, GravityGenerator, "func_gravity_generator" )
{
	{ &EV_ZeroG_GenPostSpawn,      &GravityGenerator::PostSpawn },
	{ &EV_ZeroG_SetGravityEnabled, &GravityGenerator::SetGravityEnabled },
	{ &EV_ZeroG_ZoneId,            &GravityGenerator::SetZoneId },
	{ &EV_ZeroG_Enable,            &GravityGenerator::EnableGen },
	{ &EV_ZeroG_Disable,           &GravityGenerator::DisableGen },
	{ &EV_ZeroG_Repair,            &GravityGenerator::RepairEvent },
	{ &EV_Use,                     &GravityGenerator::OnUse },
	{ &EV_Activate,                &GravityGenerator::OnActivate },
	{ &EV_Damage,                  &GravityGenerator::OnDamage },
	{ &EV_Killed,                  &GravityGenerator::OnKilled },
	{ NULL, NULL }
};

GravityGenerator::GravityGenerator()
{
	if ( LoadingSavegame )
	{
		return;
	}
	takedamage = DAMAGE_YES;
	health = 100.0f;
	max_health = 100.0f;
	setContents( CONTENTS_SOLID | CONTENTS_USABLE );
	PostEvent( EV_ZeroG_GenPostSpawn, EV_POSTSPAWN );
}

void GravityGenerator::PostSpawn( Event* )
{
	if ( health <= 0.0f )
	{
		health = 100.0f;
	}
	max_health = health;
	const float pos[3] = { origin.x, origin.y, origin.z };
	hz_sim::ZeroGSystem::Get().RegisterGravityGenerator( entnum, pos, zoneId_, enabled_, max_health );
}

void GravityGenerator::SetGravityEnabled( Event* ev )
{
	enabled_ = ( ev->NumArgs() > 0 ) ? ( ev->GetBoolean( 1 ) != qfalse ) : true;
	hz_sim::ZeroGSystem::Get().SetGravityGeneratorEnabled( entnum, enabled_ );
}

void GravityGenerator::SetZoneId( Event* ev )
{
	if ( ev->NumArgs() > 0 )
	{
		zoneId_ = ev->GetInteger( 1 );
		const float pos[3] = { origin.x, origin.y, origin.z };
		hz_sim::ZeroGSystem::Get().RegisterGravityGenerator( entnum, pos, zoneId_, enabled_, max_health );
	}
}

void GravityGenerator::EnableGen( Event* )
{
	enabled_ = true;
	hz_sim::ZeroGSystem::Get().SetGravityGeneratorEnabled( entnum, true );
}

void GravityGenerator::DisableGen( Event* )
{
	enabled_ = false;
	hz_sim::ZeroGSystem::Get().SetGravityGeneratorEnabled( entnum, false );
}

void GravityGenerator::RepairEvent( Event* ev )
{
	const float amount = ( ev->NumArgs() > 0 ) ? ev->GetFloat( 1 ) : 100.0f;
	hz_sim::ZeroGSystem::Get().RepairGravityGenerator( entnum, amount );
	if ( const hz_sim::GravityGeneratorState* st = hz_sim::ZeroGSystem::Get().GetGravityGenerator( entnum ) )
	{
		health = st->health;
		enabled_ = st->enabled;
	}
}

void GravityGenerator::OnUse( Event* )
{
	auto& zg = hz_sim::ZeroGSystem::Get();
	const hz_sim::GravityGeneratorState* st = zg.GetGravityGenerator( entnum );
	if ( st && st->damaged )
	{
		zg.RepairGravityGenerator( entnum, 50.0f );
		if ( const hz_sim::GravityGeneratorState* updated = zg.GetGravityGenerator( entnum ) )
		{
			health = updated->health;
			enabled_ = updated->enabled;
		}
		return;
	}
	enabled_ = !enabled_;
	zg.SetGravityGeneratorEnabled( entnum, enabled_ );
}

void GravityGenerator::OnActivate( Event* ev )
{
	OnUse( ev );
}

void GravityGenerator::OnDamage( Event* ev )
{
	const float dmgVal = ( ev->NumArgs() >= 1 ) ? ev->GetFloat( 1 ) : 25.0f;
	const float pos[3] = { origin.x, origin.y, origin.z };
	auto& zg = hz_sim::ZeroGSystem::Get();
	zg.RegisterGravityGenerator( entnum, pos, zoneId_, enabled_, max_health );
	zg.DamageGravityGenerator( entnum, dmgVal );
	if ( const hz_sim::GravityGeneratorState* st = zg.GetGravityGenerator( entnum ) )
	{
		health = st->health;
		enabled_ = st->enabled;
	}
}

void GravityGenerator::OnKilled( Event* )
{
	const float pos[3] = { origin.x, origin.y, origin.z };
	auto& zg = hz_sim::ZeroGSystem::Get();
	zg.RegisterGravityGenerator( entnum, pos, zoneId_, enabled_, max_health );
	zg.DamageGravityGenerator( entnum, max_health + 100.0f );
	health = 0.0f;
	enabled_ = false;
}

void GravityGenerator::Archive( Archiver& arc )
{
	ScriptSlave::Archive( arc );
	arc.ArchiveInteger( &zoneId_ );
	arc.ArchiveBool( &enabled_ );
}

#endif // HAZARD_SIM_MODULE
