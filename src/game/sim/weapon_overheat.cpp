/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "weapon_overheat.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "ai_unified.h"
#include "ammo.h"
#include "archive.h"
#include "player.h"
#include "progression_system.h"
#include "weapon.h"
#include "zerog_system.h"
#endif

namespace hz_sim
{
namespace
{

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

bool ContainsNoCase( const std::string& hay, const char* needleLower )
{
	return needleLower && hay.find( needleLower ) != std::string::npos;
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

} // namespace

bool IsThermalFedWeaponName( const char* classname )
{
	const std::string lower = ToLowerAscii( classname );
	if ( lower.empty() )
	{
		return false;
	}
	if ( ContainsNoCase( lower, "sniper" ) || ContainsNoCase( lower, "batleth" ) )
	{
		return false;
	}
	static constexpr const char* kThermalTokens[] = {
		"phaser",
		"compressionrifle",
		"burstrifle",
		"fieldassaultrifle",
		"i-mod",
		"imod",
	};
	for ( const char* tok : kThermalTokens )
	{
		if ( ContainsNoCase( lower, tok ) )
		{
			return true;
		}
	}
	return false;
}

bool IsSpecialChargeWeaponName( const char* classname )
{
	const std::string lower = ToLowerAscii( classname );
	if ( lower.empty() || ContainsNoCase( lower, "batleth" ) )
	{
		return false;
	}
	static constexpr const char* kSpecialTokens[] = {
		"photonburst",
		"grenadelauncher",
		"federationsniperrifle",
		"tetryongatlinggun",
		"romulandisruptor",
		"romulanradgun",
		"drullstaff",
		"idryllgauntlet",
		"attrexianrifle",
		"attrexianpistol",
	};
	for ( const char* tok : kSpecialTokens )
	{
		if ( ContainsNoCase( lower, tok ) )
		{
			return true;
		}
	}
	return false;
}

bool IsPhaserWeaponName( const char* classname )
{
	const std::string lower = ToLowerAscii( classname );
	return !lower.empty() && ContainsNoCase( lower, "phaser" );
}

bool IsThermalFedWeapon( const Weapon& weapon )
{
#ifdef HAZARD_SIM_MODULE
	if ( IsThermalFedWeaponName( weapon.getName().c_str() ) )
	{
		return true;
	}
	return IsThermalFedWeaponName( weapon.getArchetype().c_str() );
#else
	(void)weapon;
	return false;
#endif
}

bool IsSpecialChargeWeapon( const Weapon& weapon )
{
#ifdef HAZARD_SIM_MODULE
	if ( IsSpecialChargeWeaponName( weapon.getName().c_str() ) )
	{
		return true;
	}
	return IsSpecialChargeWeaponName( weapon.getArchetype().c_str() );
#else
	(void)weapon;
	return false;
#endif
}

bool IsThermalLocked( const WeaponThermalState& state )
{
	return state.phase == ThermalPhase::Overheated || state.phase == ThermalPhase::VentPenalty;
}

void UpdateThermalState( WeaponThermalState& state,
						 float dt,
						 bool firing,
						 bool inVacuum,
						 float heatGenMult,
						 float coolWindowMult )
{
	if ( !( dt > 0.0f ) )
	{
		return;
	}
	const double safeCoolMult = ( coolWindowMult > 0.5f ) ? static_cast<double>( coolWindowMult ) : 0.5;
	const double halfSpan = 0.12 * safeCoolMult;
	state.coolWinMin = static_cast<float>( std::clamp( 0.54 - halfSpan, 0.10, 0.45 ) );
	state.coolWinMax = static_cast<float>( std::clamp( 0.54 + halfSpan, 0.60, 0.90 ) );
	const float safeHeatMult = ( heatGenMult >= 0.0f ) ? heatGenMult : 1.0f;

	if ( state.phase == ThermalPhase::VentSuccess )
	{
		state.phase = ThermalPhase::Nominal;
	}

	if ( state.phase == ThermalPhase::Overheated || state.phase == ThermalPhase::VentPenalty )
	{
		const float dur = std::max( 0.5f, state.ventDurationSec );
		state.ventProgress = std::min( 1.0f, state.ventProgress + dt / dur );
		state.heat = std::max( 0.0f, 1.0f - state.ventProgress );
		if ( state.ventProgress >= 1.0f )
		{
			state.heat = 0.0f;
			state.ventProgress = 0.0f;
			state.ventDurationSec = 2.2f;
			state.overloadLocked = false;
			state.phase = ThermalPhase::Nominal;
		}
		return;
	}

	if ( firing )
	{
		state.graceTimer = 0.25f;
		const float vacHeatMult = inVacuum ? 1.35f : 1.0f;
		state.heat = std::min( 1.0f, state.heat + dt * 0.35f * vacHeatMult * safeHeatMult );
		if ( state.heat >= 1.0f )
		{
			state.phase = ThermalPhase::Overheated;
			state.ventProgress = 0.0f;
			state.ventDurationSec = 2.2f;
			state.overloadLocked = false;
		}
		return;
	}

	float coolDt = dt;
	if ( state.graceTimer > 0.0f )
	{
		if ( coolDt <= state.graceTimer )
		{
			state.graceTimer = std::max( 0.0f, state.graceTimer - coolDt );
			return;
		}
		coolDt -= state.graceTimer;
		state.graceTimer = 0.0f;
	}

	float perkCoolMult = 1.0f;
#ifdef HAZARD_SIM_MODULE
	perkCoolMult = std::max( 0.1f, ProgressionSystem::Get().GetThermalCoolRateMultiplier() );
#endif
	const float vacCoolMult = inVacuum ? 0.40f : 1.0f;
	state.heat = std::max( 0.0f, state.heat - coolDt * 0.28f * vacCoolMult * perkCoolMult );
	state.phase = ThermalPhase::Nominal;
}

bool TryActiveCool( WeaponThermalState& state )
{
	if ( state.phase != ThermalPhase::Overheated || state.overloadLocked )
	{
		return false;
	}
	if ( state.ventProgress >= state.coolWinMin && state.ventProgress <= state.coolWinMax )
	{
		state.heat = 0.0f;
		state.ventProgress = 0.0f;
		state.ventDurationSec = 2.2f;
		state.graceTimer = 0.0f;
		state.overloadLocked = false;
		state.phase = ThermalPhase::VentSuccess;
		return true;
	}
	state.phase = ThermalPhase::VentPenalty;
	state.ventDurationSec += 0.5f;
	return false;
}

void AddThermalHeat( WeaponThermalState& state, float amount, bool inVacuum, float heatGenMult )
{
	if ( !( amount > 0.0f ) || IsThermalLocked( state ) )
	{
		return;
	}
	if ( state.phase == ThermalPhase::VentSuccess )
	{
		state.phase = ThermalPhase::Nominal;
	}
	const float vacHeatMult = inVacuum ? 1.35f : 1.0f;
	const float safeHeatMult = ( heatGenMult >= 0.0f ) ? heatGenMult : 1.0f;
	state.graceTimer = 0.25f;
	state.heat = std::min( 1.0f, state.heat + amount * vacHeatMult * safeHeatMult );
	if ( state.heat >= 1.0f )
	{
		state.phase = ThermalPhase::Overheated;
		state.ventProgress = 0.0f;
		state.ventDurationSec = 2.2f;
		state.overloadLocked = false;
	}
}

void TriggerOverloadThermal( WeaponThermalState& state )
{
	state.heat = 1.0f;
	state.phase = ThermalPhase::Overheated;
	state.ventProgress = 0.0f;
	state.ventDurationSec = 3.5f;
	state.graceTimer = 0.0f;
	state.overloadLocked = true;
}

SpecialChargeDropSpec SelectSpecialChargeDropSpec( const char* killerWeaponName, const char* ammoType )
{
	const std::string w = ToLowerAscii( killerWeaponName );
	const std::string a = ToLowerAscii( ammoType );

	if ( ContainsNoCase( w, "drull" ) || ContainsNoCase( w, "idryll" ) ||
		 ContainsNoCase( w, "attrexian" ) || a == "idryll" )
	{
		return { "models/item/ammo_idryll_small.tik", "Idryll", 25 };
	}
	if ( ContainsNoCase( w, "disruptor" ) || a == "disruptor" )
	{
		return { "models/item/ammo_small.tik", "Disruptor", 15 };
	}
	if ( ContainsNoCase( w, "tetryon" ) || ContainsNoCase( w, "radgun" ) || a == "plasma" )
	{
		return { "models/item/ammo_small.tik", "Plasma", 15 };
	}
	if ( ContainsNoCase( w, "photon" ) || ContainsNoCase( w, "grenade" ) ||
		 ContainsNoCase( w, "sniper" ) || a == "fed" )
	{
		return { "models/item/ammo_fed_small.tik", "Fed", 25 };
	}
	return { "models/item/ammo_fed_small.tik", "Fed", 20 };
}

bool TryDropSpecialChargeAmmo( const Weapon* killerWeapon, const float origin[3] )
{
	if ( !origin || !killerWeapon )
	{
		return false;
	}
#ifdef HAZARD_SIM_MODULE
	const Weapon* dropSource = IsSpecialChargeWeapon( *killerWeapon ) ? killerWeapon : nullptr;
	if ( !dropSource )
	{
		Sentient* owner = killerWeapon->GetOwner();
		if ( owner )
		{
			Item* cur = nullptr;
			const int count = owner->NumInventoryItems();
			for ( int i = 0; i < count; ++i )
			{
				cur = owner->NextItem( cur );
				if ( !cur )
				{
					break;
				}
				if ( cur->isSubclassOf( Weapon ) )
				{
					const Weapon* w = static_cast<const Weapon*>( cur );
					if ( IsSpecialChargeWeapon( *w ) )
					{
						dropSource = w;
						break;
					}
				}
			}
		}
	}

	if ( !dropSource )
	{
		return false;
	}
	if ( G_Random() > 0.35f )
	{
		return false;
	}

	const char* wname = dropSource->getName().c_str();
	const str ammoStr = const_cast<Weapon*>( dropSource )->GetAmmoType( FIRE_MODE1 );
	const SpecialChargeDropSpec spec = SelectSpecialChargeDropSpec( wname, ammoStr.c_str() );

	// Skip or fallback cleanly when an EF2 ammo .tik model does not exist in EF1 data.
	const char* modelPath = spec.modelPath;
	if ( !modelPath || gi.FS_ReadFile( modelPath, nullptr, qtrue ) <= 0 )
	{
		static const char* kFallbackModels[] = {
			"models/item/ammo_small.tik",
			"models/powerups/ammo_energy.tik"
		};
		modelPath = nullptr;
		for ( const char* fb : kFallbackModels )
		{
			if ( gi.FS_ReadFile( fb, nullptr, qtrue ) > 0 )
			{
				modelPath = fb;
				break;
			}
		}
		if ( !modelPath )
		{
			return false;
		}
	}

	AmmoEntity* drop = new AmmoEntity();
	drop->setModel( modelPath );
	drop->CancelEventsOfType( EV_ProcessInitCommands );
	if ( drop->edict->s.modelindex > 0 )
	{
		drop->ProcessInitCommands( drop->edict->s.modelindex );
	}
	drop->setName( spec.ammoName );
	drop->setAmount( static_cast<float>( spec.amount ) );
	drop->setSize( Vector( -16.0f, -16.0f, 0.0f ), Vector( 16.0f, 16.0f, 24.0f ) );
	drop->setOrigin( Vector( origin[0], origin[1], origin[2] + 16.0f ) );
	drop->PlaceItem();
	drop->velocity = Vector( G_CRandom( 40.0f ), G_CRandom( 40.0f ), 140.0f );
	drop->PostEvent( EV_FadeOut, 30.0f );
	return true;
#else
	return false;
#endif
}

ActiveWeaponThermalTelemetry GetWeaponThermalTelemetry( const Weapon* weapon )
{
	ActiveWeaponThermalTelemetry tel;
#ifdef HAZARD_SIM_MODULE
	if ( !weapon )
	{
		return tel;
	}
	tel.valid = true;
	tel.isThermal = IsThermalFedWeapon( *weapon );
	const WeaponThermalState& st = weapon->GetThermalState();
	tel.heat = st.heat;
	tel.phase = static_cast<uint8_t>( st.phase );
	tel.ventProgress = st.ventProgress;
	tel.coolWinMin = st.coolWinMin;
	tel.coolWinMax = st.coolWinMax;
	tel.phaserMode = static_cast<uint8_t>( weapon->GetPhaserMode() );
	tel.freqBand = weapon->GetFreqBand();
	const Sentient* owner = weapon->GetOwner();
	const float pos[3] = {
		owner ? owner->centroid.x : weapon->origin.x,
		owner ? owner->centroid.y : weapon->origin.y,
		owner ? owner->centroid.z : weapon->origin.z,
	};
	tel.inVacuum = ZeroGSystem::Get().IsPointInVacuum( pos );
#else
	(void)weapon;
#endif
	return tel;
}

ActiveWeaponThermalTelemetry GetActiveWeaponThermal( const Player* player )
{
#ifdef HAZARD_SIM_MODULE
	if ( !player )
	{
		return {};
	}
	Player* mutPlayer = const_cast<Player*>( player );
	Weapon* weap = mutPlayer->GetActiveWeapon( WEAPON_DUAL );
	if ( !weap )
	{
		weap = mutPlayer->GetActiveWeapon( WEAPON_RIGHT );
	}
	if ( !weap )
	{
		weap = mutPlayer->GetActiveWeapon( WEAPON_LEFT );
	}
	ActiveWeaponThermalTelemetry tel = GetWeaponThermalTelemetry( weap );
	const float pos[3] = { player->centroid.x, player->centroid.y, player->centroid.z };
	tel.inVacuum = ZeroGSystem::Get().IsPointInVacuum( pos );
	return tel;
#else
	(void)player;
	return {};
#endif
}

bool SerializeThermalState( const WeaponThermalState& state, std::vector<uint8_t>& out )
{
	out.clear();
	const uint8_t phaseByte = static_cast<uint8_t>( state.phase );
	const uint8_t lockByte = state.overloadLocked ? 1u : 0u;
	WriteBytes( out, &state.heat, sizeof( float ) );
	WriteBytes( out, &phaseByte, sizeof( uint8_t ) );
	WriteBytes( out, &state.ventProgress, sizeof( float ) );
	WriteBytes( out, &state.ventDurationSec, sizeof( float ) );
	WriteBytes( out, &state.graceTimer, sizeof( float ) );
	WriteBytes( out, &state.coolWinMin, sizeof( float ) );
	WriteBytes( out, &state.coolWinMax, sizeof( float ) );
	WriteBytes( out, &lockByte, sizeof( uint8_t ) );
	return true;
}

bool DeserializeThermalState( WeaponThermalState& state, const uint8_t* data, size_t size )
{
	if ( !data )
	{
		return false;
	}
	size_t offset = 0;
	uint8_t phaseByte = 0;
	uint8_t lockByte = 0;
	WeaponThermalState tmp;
	if ( !ReadBytes( data, size, offset, &tmp.heat, sizeof( float ) ) ||
		 !ReadBytes( data, size, offset, &phaseByte, sizeof( uint8_t ) ) ||
		 !ReadBytes( data, size, offset, &tmp.ventProgress, sizeof( float ) ) ||
		 !ReadBytes( data, size, offset, &tmp.ventDurationSec, sizeof( float ) ) ||
		 !ReadBytes( data, size, offset, &tmp.graceTimer, sizeof( float ) ) ||
		 !ReadBytes( data, size, offset, &tmp.coolWinMin, sizeof( float ) ) ||
		 !ReadBytes( data, size, offset, &tmp.coolWinMax, sizeof( float ) ) ||
		 !ReadBytes( data, size, offset, &lockByte, sizeof( uint8_t ) ) )
	{
		return false;
	}
	if ( phaseByte > static_cast<uint8_t>( ThermalPhase::VentPenalty ) )
	{
		return false;
	}
	tmp.phase = static_cast<ThermalPhase>( phaseByte );
	tmp.overloadLocked = ( lockByte != 0u );
	state = tmp;
	return true;
}

void ArchiveThermalState( Archiver& arc, WeaponThermalState& state )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveFloat( &state.heat );
	uint8_t phaseByte = static_cast<uint8_t>( state.phase );
	arc.ArchiveByte( &phaseByte );
	if ( arc.Loading() )
	{
		state.phase = ( phaseByte <= static_cast<uint8_t>( ThermalPhase::VentPenalty ) )
			? static_cast<ThermalPhase>( phaseByte )
			: ThermalPhase::Nominal;
	}
	arc.ArchiveFloat( &state.ventProgress );
	arc.ArchiveFloat( &state.ventDurationSec );
	arc.ArchiveFloat( &state.graceTimer );
	arc.ArchiveFloat( &state.coolWinMin );
	arc.ArchiveFloat( &state.coolWinMax );
	arc.ArchiveBool( &state.overloadLocked );
#else
	(void)arc;
	(void)state;
#endif
}

WeaponOverheatSystem& WeaponOverheatSystem::Get()
{
	static WeaponOverheatSystem instance;
	return instance;
}

void WeaponOverheatSystem::Reset()
{
	for ( const ActiveThermalCore& core : tossState_.activeCores )
	{
		NotifyHazard( core.coreId, core.pos, core.panicRadius, false );
	}
	weaponState_ = WeaponThermalState{};
	tossState_ = ThermalCoreTossState{};
}

bool WeaponOverheatSystem::IsOverheatWeapon( const char* weaponName )
{
	return IsThermalFedWeaponName( weaponName );
}

void WeaponOverheatSystem::SetWeaponThermalState( const WeaponThermalState& state )
{
	weaponState_ = state;
}

void WeaponOverheatSystem::SetWeaponThermalState( float heat, bool overheated )
{
	const float clamped = std::isnan( heat ) ? 0.0f : std::clamp( heat, 0.0f, 1.0f );
	weaponState_.heat = clamped;
	weaponState_.phase = overheated ? ThermalPhase::Overheated : ThermalPhase::Nominal;
	if ( !overheated )
	{
		weaponState_.ventProgress = 0.0f;
		weaponState_.overloadLocked = false;
	}
}

const WeaponThermalState& WeaponOverheatSystem::GetWeaponThermalState() const
{
	return weaponState_;
}

WeaponThermalState& WeaponOverheatSystem::GetWeaponThermalStateMutable()
{
	return weaponState_;
}

void WeaponOverheatSystem::SetHazardCallback( ThermalCoreHazardCallback cb )
{
	hazardCallback_ = cb;
}

float WeaponOverheatSystem::GetThermalCoreCooldownSec() const
{
	return tossState_.coreCooldownSec;
}

bool WeaponOverheatSystem::CanEjectThermalCore( const char* weaponName ) const
{
	return CanEjectThermalCore( weaponName, weaponState_ );
}

bool WeaponOverheatSystem::CanEjectThermalCore( const char* weaponName, const WeaponThermalState& weaponState ) const
{
	if ( !IsOverheatWeapon( weaponName ) )
	{
		return false;
	}
	if ( tossState_.coreCooldownSec > 0.0f )
	{
		return false;
	}
	const bool overheated = ( weaponState.phase == ThermalPhase::Overheated ||
							  weaponState.phase == ThermalPhase::VentPenalty );
	return overheated || ( !std::isnan( weaponState.heat ) && weaponState.heat >= kThermalCoreMinHeat );
}

const std::vector<ActiveThermalCore>& WeaponOverheatSystem::GetActiveThermalCores() const
{
	return tossState_.activeCores;
}

bool WeaponOverheatSystem::TryEjectThermalCore( const char* weaponName,
												const float origin[3],
												const float throwDir[3],
												float throwSpeed,
												bool inVacuum,
												ThermalCoreEvent& outEv )
{
	return TryEjectThermalCore( weaponName, weaponState_, origin, throwDir, throwSpeed, inVacuum, outEv );
}

bool WeaponOverheatSystem::TryEjectThermalCore( const char* weaponName,
												WeaponThermalState& weaponState,
												const float origin[3],
												const float throwDir[3],
												float throwSpeed,
												bool inVacuum,
												ThermalCoreEvent& outEv )
{
	outEv = ThermalCoreEvent{};
	if ( !origin || !throwDir || !CanEjectThermalCore( weaponName, weaponState ) )
	{
		return false;
	}

	// Emergency thermal core dump resets weapon heat immediately back to nominal.
	weaponState.heat = 0.0f;
	weaponState.phase = ThermalPhase::Nominal;
	weaponState.ventProgress = 0.0f;
	weaponState.ventDurationSec = 2.2f;
	weaponState.graceTimer = 0.0f;
	weaponState.overloadLocked = false;
	if ( &weaponState != &weaponState_ )
	{
		weaponState_ = weaponState;
	}

	tossState_.coreCooldownSec = kThermalCoreCooldownSec;

	float dx = throwDir[0];
	float dy = throwDir[1];
	float dz = throwDir[2];
	const float len = std::sqrt( dx * dx + dy * dy + dz * dz );
	if ( len > 1e-5f )
	{
		dx /= len;
		dy /= len;
		dz /= len;
	}
	else
	{
		dx = 1.0f;
		dy = 0.0f;
		dz = 0.0f;
	}
	const float speed = ( !std::isnan( throwSpeed ) && throwSpeed > 0.0f ) ? throwSpeed : 0.0f;

	ActiveThermalCore core;
	core.coreId = tossState_.nextCoreId++;
	core.pos[0] = origin[0];
	core.pos[1] = origin[1];
	core.pos[2] = origin[2];
	core.vel[0] = dx * speed;
	core.vel[1] = dy * speed;
	core.vel[2] = dz * speed;
	core.floorZ = origin[2] - 48.0f;
	core.fuseSec = kThermalCoreFuseSec;
	core.blastRadius = kThermalCoreBlastRadius;
	core.blastDamage = kThermalCoreBlastDamage;
	core.panicRadius = kThermalCorePanicRadius;
	core.inVacuum = inVacuum;

	tossState_.activeCores.push_back( core );
	NotifyHazard( core.coreId, core.pos, core.panicRadius, true );

	outEv.coreId = core.coreId;
	std::memcpy( outEv.origin, core.pos, sizeof( outEv.origin ) );
	std::memcpy( outEv.velocity, core.vel, sizeof( outEv.velocity ) );
	outEv.fuseSec = core.fuseSec;
	outEv.blastRadius = core.blastRadius;
	outEv.blastDamage = core.blastDamage;
	outEv.panicRadius = core.panicRadius;
	return true;
}

void WeaponOverheatSystem::TickThermalCores( float dtSec,
											 bool nearCryoOrReplicator,
											 std::vector<ThermalCoreDetonation>& outDetonations )
{
	outDetonations.clear();
	if ( !( dtSec > 0.0f ) )
	{
		return;
	}

	const float cooldownRate = nearCryoOrReplicator ? 2.0f : 1.0f;
	tossState_.coreCooldownSec = std::max( 0.0f, tossState_.coreCooldownSec - dtSec * cooldownRate );

	for ( size_t i = 0; i < tossState_.activeCores.size(); )
	{
		ActiveThermalCore& core = tossState_.activeCores[i];
		const float gravity = core.inVacuum ? 0.0f : kThermalCoreGravity;
		core.vel[2] -= gravity * dtSec;
		core.pos[0] += core.vel[0] * dtSec;
		core.pos[1] += core.vel[1] * dtSec;
		core.pos[2] += core.vel[2] * dtSec;

		if ( !core.inVacuum && core.pos[2] < core.floorZ )
		{
			core.pos[2] = core.floorZ;
			if ( core.vel[2] < 0.0f )
			{
				core.vel[2] = -core.vel[2] * 0.35f;
			}
			core.vel[0] *= 0.65f;
			core.vel[1] *= 0.65f;
		}

		core.fuseSec -= dtSec;
		if ( core.fuseSec <= 0.0f )
		{
			NotifyHazard( core.coreId, core.pos, core.panicRadius, false );
			ThermalCoreDetonation det;
			det.coreId = core.coreId;
			std::memcpy( det.pos, core.pos, sizeof( det.pos ) );
			det.radius = core.blastRadius;
			det.damage = core.blastDamage;
			det.breaksBorgAdaptation = true;
			det.detonatesConsoles = true;
			outDetonations.push_back( det );
			tossState_.activeCores.erase( tossState_.activeCores.begin() + static_cast<ptrdiff_t>( i ) );
		}
		else
		{
			NotifyHazard( core.coreId, core.pos, core.panicRadius, true );
			++i;
		}
	}
}

void WeaponOverheatSystem::NotifyHazard( int coreId, const float pos[3], float radius, bool active ) const
{
	if ( hazardCallback_ )
	{
		hazardCallback_( coreId, pos, radius, active );
		return;
	}
#ifdef HAZARD_SIM_MODULE
	if ( active )
	{
		UnifiedAiSystem::Get().RegisterThermalCoreHazard( coreId, pos, radius );
	}
	else
	{
		UnifiedAiSystem::Get().ClearThermalCoreHazard( coreId );
	}
#else
	(void)coreId;
	(void)pos;
	(void)radius;
	(void)active;
#endif
}

} // namespace hz_sim
