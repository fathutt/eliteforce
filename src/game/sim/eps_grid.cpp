/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "eps_grid.h"
#include "ship_deck_graph.h"

#include <algorithm>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "archive.h"
#include "entity.h"
#include "player.h"
#include "scriptslave.h"

extern void G_SyncForcefieldDoors( bool powered );
extern void G_ResetForcefieldDoorTracking( void );
extern void G_ArchiveForcefieldDoorTracking( Archiver& arc );
#endif

namespace hz_sim
{
namespace
{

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

EpsGridManager& EpsGridManager::Get()
{
	static EpsGridManager instance;
	return instance;
}

void EpsGridManager::Reset()
{
	budgetMW_ = 100;
	alloc_ = { 25, 25, 25, 25 };
	profile_ = EpsProfile::Balanced;
	epsGridEnabled_ = true;
	terminals_.clear();
#ifdef HAZARD_SIM_MODULE
	G_ResetForcefieldDoorTracking();
#endif
}

void EpsGridManager::SetEpsGridEnabled( bool enabled )
{
	epsGridEnabled_ = enabled;
	SyncWorldSystems();
}

bool EpsGridManager::IsEpsGridEnabled() const
{
	return epsGridEnabled_;
}

void EpsGridManager::SyncWorldSystems() const
{
	ShipDeckGraph::Get().SyncGlobalEpsToSectors( alloc_, IsBlackout() );
#ifdef HAZARD_SIM_MODULE
	G_SyncForcefieldDoors( AreForcefieldsPowered() );
#endif
}

void EpsGridManager::SetBudgetMW( int totalMW )
{
	budgetMW_ = std::max( 0, totalMW );
	int sum = alloc_[0] + alloc_[1] + alloc_[2] + alloc_[3];
	if ( sum > budgetMW_ )
	{
		int excess = sum - budgetMW_;
		for ( int i = 3; i >= 0 && excess > 0; --i )
		{
			const int cut = std::min( alloc_[static_cast<size_t>( i )], excess );
			alloc_[static_cast<size_t>( i )] -= cut;
			excess -= cut;
		}
		SyncWorldSystems();
	}
}

int EpsGridManager::GetBudgetMW() const
{
	return budgetMW_;
}

bool EpsGridManager::SetChannelAllocation( EpsChannel ch, int mw )
{
	const size_t idx = static_cast<size_t>( ch );
	if ( idx >= alloc_.size() || mw < 0 )
	{
		return false;
	}
	int otherSum = 0;
	for ( size_t i = 0; i < alloc_.size(); ++i )
	{
		if ( i != idx )
		{
			otherSum += alloc_[i];
		}
	}
	if ( otherSum > budgetMW_ || mw > budgetMW_ - otherSum )
	{
		return false;
	}
	alloc_[idx] = mw;
	SyncWorldSystems();
	return true;
}

int EpsGridManager::GetChannelAllocation( EpsChannel ch ) const
{
	const size_t idx = static_cast<size_t>( ch );
	return ( idx < alloc_.size() ) ? alloc_[idx] : 0;
}

void EpsGridManager::ApplyProfile( EpsProfile profile )
{
	profile_ = profile;
	std::array<int, 4> weights{ 25, 25, 25, 25 };
	switch ( profile )
	{
	case EpsProfile::Balanced:
		weights = { 25, 25, 25, 25 };
		break;
	case EpsProfile::Combat:
		weights = { 30, 20, 15, 35 };
		break;
	case EpsProfile::LifeSupport:
		weights = { 35, 35, 20, 10 };
		break;
	case EpsProfile::StealthBlackout:
		weights = { 40, 25, 0, 35 };
		break;
	}
	int assigned = 0;
	for ( size_t i = 0; i < 4; ++i )
	{
		alloc_[i] = ( budgetMW_ * weights[i] ) / 100;
		assigned += alloc_[i];
	}
	alloc_[0] += std::max( 0, budgetMW_ - assigned );
	SyncWorldSystems();
}

void EpsGridManager::ApplyAlertRoutingBias( DeckAlertLevel alertLevel )
{
	if ( !epsGridEnabled_ )
	{
		return;
	}
	// Called by ShipDeckGraph::SetShipAlertMode to align EPS channels without
	// recursively calling SyncGlobalEpsToSectors back into ShipDeckGraph.
	std::array<int, 4> weights{ 25, 25, 25, 25 };
	switch ( alertLevel )
	{
	case DeckAlertLevel::Normal:
		profile_ = EpsProfile::Balanced;
		weights = { 25, 25, 25, 25 };
		break;
	case DeckAlertLevel::YellowAlert:
		profile_ = EpsProfile::Balanced;
		weights = { 30, 25, 20, 25 };
		break;
	case DeckAlertLevel::RedAlert:
		profile_ = EpsProfile::Combat;
		weights = { 30, 20, 15, 35 };
		break;
	case DeckAlertLevel::BlueAlert:
		profile_ = EpsProfile::LifeSupport;
		weights = { 35, 35, 20, 10 };
		break;
	case DeckAlertLevel::Blackout:
		profile_ = EpsProfile::StealthBlackout;
		// Power down lighting, forcefields, and turrets (< 15 MW) while holding gravity.
		weights = { 10, 80, 0, 10 };
		break;
	}
	int assigned = 0;
	for ( size_t i = 0; i < 4; ++i )
	{
		alloc_[i] = ( budgetMW_ * weights[i] ) / 100;
		assigned += alloc_[i];
	}
	// Put rounding remainder into Gravity so Blackout does not accidentally re-power Forcefields.
	alloc_[static_cast<size_t>( EpsChannel::Gravity )] += std::max( 0, budgetMW_ - assigned );
#ifdef HAZARD_SIM_MODULE
	G_SyncForcefieldDoors( AreForcefieldsPowered() );
#endif
}

EpsProfile EpsGridManager::CycleProfile()
{
	const uint8_t next = static_cast<uint8_t>( ( static_cast<uint8_t>( profile_ ) + 1u ) % 4u );
	ApplyProfile( static_cast<EpsProfile>( next ) );
	return profile_;
}

EpsProfile EpsGridManager::GetCurrentProfile() const
{
	return profile_;
}

bool EpsGridManager::IsBlackout() const
{
	return GetChannelAllocation( EpsChannel::LightingSensors ) < kMinPoweredMW;
}

bool EpsGridManager::AreForcefieldsPowered() const
{
	if ( !ShipDeckGraph::ComputeAlertEffects( ShipDeckGraph::Get().GetShipAlertMode() ).powerTurretsAndFields )
	{
		return false;
	}
	if ( !epsGridEnabled_ )
	{
		return true;
	}
	return GetChannelAllocation( EpsChannel::Forcefields ) >= kMinPoweredMW;
}

bool EpsGridManager::IsGravityPowered() const
{
	if ( !epsGridEnabled_ )
	{
		return true;
	}
	return GetChannelAllocation( EpsChannel::Gravity ) >= kMinPoweredMW;
}

bool EpsGridManager::AreTurretsPowered() const
{
	if ( !ShipDeckGraph::ComputeAlertEffects( ShipDeckGraph::Get().GetShipAlertMode() ).powerTurretsAndFields )
	{
		return false;
	}
	return GetChannelAllocation( EpsChannel::TurretsMedbays ) >= kMinPoweredMW;
}

float EpsGridManager::GetMedbayRegenScale() const
{
	return static_cast<float>( GetChannelAllocation( EpsChannel::TurretsMedbays ) ) / 25.0f;
}

void EpsGridManager::RegisterTerminal( int id, const float origin[3], float maxHealth )
{
	for ( EpsTerminalState& t : terminals_ )
	{
		if ( t.id == id )
		{
			if ( origin )
			{
				t.origin[0] = origin[0];
				t.origin[1] = origin[1];
				t.origin[2] = origin[2];
			}
			return;
		}
	}
	EpsTerminalState st;
	st.id = id;
	st.maxHealth = std::max( 1.0f, maxHealth );
	st.health = st.maxHealth;
	if ( origin )
	{
		st.origin[0] = origin[0];
		st.origin[1] = origin[1];
		st.origin[2] = origin[2];
	}
	terminals_.push_back( st );
}

bool EpsGridManager::DamageTerminal( int id, float damage )
{
	if ( damage <= 0.0f )
	{
		return false;
	}
	for ( EpsTerminalState& t : terminals_ )
	{
		if ( t.id == id )
		{
			t.health = std::max( 0.0f, t.health - damage );
			if ( t.health <= 0.0f )
			{
				t.damaged = true;
			}
			return t.damaged;
		}
	}
	return false;
}

bool EpsGridManager::RepairTerminal( int id, float amount )
{
	if ( amount <= 0.0f )
	{
		return false;
	}
	for ( EpsTerminalState& t : terminals_ )
	{
		if ( t.id == id )
		{
			if ( !t.damaged && t.health >= t.maxHealth )
			{
				return false;
			}
			t.health = std::min( t.maxHealth, t.health + amount );
			if ( t.health >= t.maxHealth * 0.5f )
			{
				t.damaged = false;
			}
			return true;
		}
	}
	return false;
}

bool EpsGridManager::TryFieldRepairTerminalAt( const float origin[3], float amount, float maxRadius )
{
	if ( !origin || amount <= 0.0f )
	{
		return false;
	}
	int bestId = -1;
	float bestDistSq = maxRadius * maxRadius;
	for ( const EpsTerminalState& t : terminals_ )
	{
		if ( !t.damaged && t.health >= t.maxHealth )
		{
			continue;
		}
		const float dx = origin[0] - t.origin[0];
		const float dy = origin[1] - t.origin[1];
		const float dz = origin[2] - t.origin[2];
		const float d2 = dx * dx + dy * dy + dz * dz;
		if ( d2 <= bestDistSq )
		{
			bestDistSq = d2;
			bestId = t.id;
		}
	}
	return ( bestId >= 0 ) ? RepairTerminal( bestId, amount ) : false;
}

const EpsTerminalState* EpsGridManager::GetTerminal( int id ) const
{
	for ( const EpsTerminalState& t : terminals_ )
	{
		if ( t.id == id )
		{
			return &t;
		}
	}
	return nullptr;
}

void EpsGridManager::SerializeState( std::vector<uint8_t>& out ) const
{
	out.clear();
	WritePod( out, budgetMW_ );
	for ( int mw : alloc_ )
	{
		WritePod( out, mw );
	}
	const uint8_t prof = static_cast<uint8_t>( profile_ );
	WritePod( out, prof );
	const uint32_t count = static_cast<uint32_t>( terminals_.size() );
	WritePod( out, count );
	for ( const EpsTerminalState& t : terminals_ )
	{
		WritePod( out, t );
	}
}

bool EpsGridManager::DeserializeState( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	int budget = 100;
	std::array<int, 4> alloc{ 25, 25, 25, 25 };
	uint8_t prof = 0;
	uint32_t count = 0;
	if ( !ReadPod( in, off, budget ) )
	{
		return false;
	}
	for ( size_t i = 0; i < 4; ++i )
	{
		if ( !ReadPod( in, off, alloc[i] ) )
		{
			return false;
		}
	}
	if ( !ReadPod( in, off, prof ) || !ReadPod( in, off, count ) || count > 4096u )
	{
		return false;
	}
	std::vector<EpsTerminalState> terms;
	terms.reserve( count );
	for ( uint32_t i = 0; i < count; ++i )
	{
		EpsTerminalState st;
		if ( !ReadPod( in, off, st ) )
		{
			return false;
		}
		terms.push_back( st );
	}
	budgetMW_ = budget;
	alloc_ = alloc;
	profile_ = static_cast<EpsProfile>( std::min<uint8_t>( prof, 3u ) );
	terminals_ = std::move( terms );
	SyncWorldSystems();
	return true;
}

void EpsGridManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveInteger( &budgetMW_ );
	for ( size_t i = 0; i < alloc_.size(); ++i )
	{
		arc.ArchiveInteger( &alloc_[i] );
	}
	int prof = static_cast<int>( profile_ );
	arc.ArchiveInteger( &prof );
	int count = static_cast<int>( terminals_.size() );
	arc.ArchiveInteger( &count );
	if ( arc.Loading() )
	{
		profile_ = static_cast<EpsProfile>( std::clamp( prof, 0, 3 ) );
		count = std::clamp( count, 0, 4096 );
		terminals_.resize( static_cast<size_t>( count ) );
	}
	for ( int i = 0; i < count; ++i )
	{
		EpsTerminalState& t = terminals_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &t.id );
		arc.ArchiveFloat( &t.origin[0] );
		arc.ArchiveFloat( &t.origin[1] );
		arc.ArchiveFloat( &t.origin[2] );
		arc.ArchiveFloat( &t.health );
		arc.ArchiveFloat( &t.maxHealth );
		arc.ArchiveBool( &t.damaged );
	}
	G_ArchiveForcefieldDoorTracking( arc );
	if ( arc.Loading() )
	{
		SyncWorldSystems();
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE

static Event EV_EpsTerminal_SetPower
(
	"setEpsPower",
	EV_DEFAULT,
	"si",
	"channel mw",
	"Sets EPS power allocation for a channel (forcefields, gravity, lighting, turrets)."
);
static Event EV_EpsTerminal_SetBudget
(
	"setEpsBudget",
	EV_DEFAULT,
	"i",
	"budget_mw",
	"Sets total EPS grid power budget in megawatts."
);
static Event EV_EpsTerminal_Repair
(
	"repair",
	EV_DEFAULT,
	"F",
	"amount",
	"Repairs a damaged EPS terminal."
);
static Event EV_EpsTerminal_PostSpawn
(
	"epsterminal_postspawn",
	EV_CODEONLY,
	NULL,
	NULL,
	"Registers EPS terminal after spawnargs are applied."
);

class EpsTerminal : public ScriptSlave
{
public:
	CLASS_PROTOTYPE( EpsTerminal );

	EpsTerminal();
	void PostSpawn( Event* ev );
	void OnUse( Event* ev );
	void OnDamage( Event* ev );
	void OnKilled( Event* ev );
	void SetEpsPower( Event* ev );
	void SetEpsBudget( Event* ev );
	void RepairEvent( Event* ev );
	virtual void Archive( Archiver& arc );
};

CLASS_DECLARATION( ScriptSlave, EpsTerminal, "func_eps_terminal" )
{
	{ &EV_EpsTerminal_PostSpawn,  &EpsTerminal::PostSpawn },
	{ &EV_Use,                    &EpsTerminal::OnUse },
	{ &EV_Damage,                 &EpsTerminal::OnDamage },
	{ &EV_Killed,                 &EpsTerminal::OnKilled },
	{ &EV_EpsTerminal_SetPower,   &EpsTerminal::SetEpsPower },
	{ &EV_EpsTerminal_SetBudget,  &EpsTerminal::SetEpsBudget },
	{ &EV_EpsTerminal_Repair,     &EpsTerminal::RepairEvent },
	{ NULL, NULL }
};

static hz_sim::EpsChannel ParseEpsChannelName( const str& name )
{
	if ( !stricmp( name.c_str(), "forcefields" ) || !stricmp( name.c_str(), "0" ) )
	{
		return hz_sim::EpsChannel::Forcefields;
	}
	if ( !stricmp( name.c_str(), "gravity" ) || !stricmp( name.c_str(), "1" ) )
	{
		return hz_sim::EpsChannel::Gravity;
	}
	if ( !stricmp( name.c_str(), "lighting" ) || !stricmp( name.c_str(), "lightingsensors" ) || !stricmp( name.c_str(), "2" ) )
	{
		return hz_sim::EpsChannel::LightingSensors;
	}
	return hz_sim::EpsChannel::TurretsMedbays;
}

EpsTerminal::EpsTerminal()
{
	if ( LoadingSavegame )
	{
		return;
	}
	takedamage = DAMAGE_YES;
	health = 100.0f;
	max_health = 100.0f;
	setContents( CONTENTS_SOLID | CONTENTS_USABLE );
	PostEvent( EV_EpsTerminal_PostSpawn, EV_POSTSPAWN );
}

void EpsTerminal::PostSpawn( Event* )
{
	if ( health <= 0.0f )
	{
		health = 100.0f;
	}
	max_health = health;
	const float pos[3] = { origin.x, origin.y, origin.z };
	hz_sim::EpsGridManager::Get().RegisterTerminal( entnum, pos, max_health );
}

void EpsTerminal::OnUse( Event* ev )
{
	Entity* user = ( ev->NumArgs() > 0 ) ? ev->GetEntity( 1 ) : nullptr;
	auto& eps = hz_sim::EpsGridManager::Get();
	const float pos[3] = { origin.x, origin.y, origin.z };
	eps.RegisterTerminal( entnum, pos, max_health );
	const hz_sim::EpsTerminalState* st = eps.GetTerminal( entnum );
	if ( st && st->damaged )
	{
		eps.RepairTerminal( entnum, 50.0f );
		Sound( "sound/ships/enterprise/ent_beep_confirm.wav", CHAN_BODY );
		return;
	}
	const hz_sim::EpsProfile nextProf = eps.CycleProfile();
	if ( user && user->isSubclassOf( Player ) )
	{
		const char* profName = "Balanced";
		switch ( nextProf )
		{
		case hz_sim::EpsProfile::Balanced:        profName = "Balanced"; break;
		case hz_sim::EpsProfile::Combat:          profName = "Combat"; break;
		case hz_sim::EpsProfile::LifeSupport:     profName = "Life Support"; break;
		case hz_sim::EpsProfile::StealthBlackout: profName = "Stealth Blackout"; break;
		}
		gi.SendServerCommand( user->edict - g_entities,
			"hudprint \"EPS Profile: %s (FF %d / Grav %d / Light %d / Tac %d MW)\"\n",
			profName,
			eps.GetChannelAllocation( hz_sim::EpsChannel::Forcefields ),
			eps.GetChannelAllocation( hz_sim::EpsChannel::Gravity ),
			eps.GetChannelAllocation( hz_sim::EpsChannel::LightingSensors ),
			eps.GetChannelAllocation( hz_sim::EpsChannel::TurretsMedbays ) );
	}
}

void EpsTerminal::OnDamage( Event* ev )
{
	const float dmgVal = ( ev->NumArgs() >= 1 ) ? ev->GetFloat( 1 ) : 25.0f;
	const float pos[3] = { origin.x, origin.y, origin.z };
	hz_sim::EpsGridManager::Get().RegisterTerminal( entnum, pos, max_health );
	hz_sim::EpsGridManager::Get().DamageTerminal( entnum, dmgVal );
}

void EpsTerminal::OnKilled( Event* )
{
	const float pos[3] = { origin.x, origin.y, origin.z };
	hz_sim::EpsGridManager::Get().RegisterTerminal( entnum, pos, max_health );
	hz_sim::EpsGridManager::Get().DamageTerminal( entnum, max_health );
}

void EpsTerminal::SetEpsPower( Event* ev )
{
	if ( ev->NumArgs() < 2 )
	{
		return;
	}
	const hz_sim::EpsChannel ch = ParseEpsChannelName( ev->GetString( 1 ) );
	const int mw = ev->GetInteger( 2 );
	hz_sim::EpsGridManager::Get().SetChannelAllocation( ch, mw );
}

void EpsTerminal::SetEpsBudget( Event* ev )
{
	if ( ev->NumArgs() < 1 )
	{
		return;
	}
	hz_sim::EpsGridManager::Get().SetBudgetMW( ev->GetInteger( 1 ) );
}

void EpsTerminal::RepairEvent( Event* ev )
{
	const float amount = ( ev->NumArgs() > 0 ) ? ev->GetFloat( 1 ) : 100.0f;
	hz_sim::EpsGridManager::Get().RepairTerminal( entnum, amount );
}

void EpsTerminal::Archive( Archiver& arc )
{
	ScriptSlave::Archive( arc );
}

#endif // HAZARD_SIM_MODULE
