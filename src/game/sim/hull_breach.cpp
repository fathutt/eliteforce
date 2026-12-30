/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "hull_breach.h"
#include "eps_grid.h"
#include "ship_deck_graph.h"
#include "zerog_system.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "archive.h"
#include "entity.h"
#include "scriptslave.h"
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

HullBreachManager& HullBreachManager::Get()
{
	static HullBreachManager instance;
	return instance;
}

void HullBreachManager::Reset()
{
	windows_.clear();
}

void HullBreachManager::RegisterWindow( int id, const float origin[3], float maxHealth )
{
	for ( HullBreachState& w : windows_ )
	{
		if ( w.id == id )
		{
			if ( origin )
			{
				w.origin[0] = origin[0];
				w.origin[1] = origin[1];
				w.origin[2] = origin[2];
			}
			return;
		}
	}
	HullBreachState st;
	st.id = id;
	st.maxHealth = std::max( 1.0f, maxHealth );
	st.health = st.maxHealth;
	if ( origin )
	{
		st.origin[0] = origin[0];
		st.origin[1] = origin[1];
		st.origin[2] = origin[2];
	}
	windows_.push_back( st );
}

HullBreachStage HullBreachManager::ApplyDamage( int id, float damage )
{
	for ( HullBreachState& w : windows_ )
	{
		if ( w.id != id )
		{
			continue;
		}
		if ( w.stage == HullBreachStage::Breached || w.stage == HullBreachStage::Sealed )
		{
			return w.stage;
		}
		w.health = std::max( 0.0f, w.health - std::max( 0.0f, damage ) );
		if ( w.health <= 0.0f )
		{
			w.stage = HullBreachStage::Breached;
			w.sealTimer = 6.5f;
			ZeroGSystem::Get().RegisterBreachHazard( w.id, w.origin, w.pullRadius, true );
		}
		else if ( w.health <= w.maxHealth * 0.65f )
		{
			w.stage = HullBreachStage::Cracked;
		}
		return w.stage;
	}
	return HullBreachStage::Intact;
}

void HullBreachManager::Tick( float dt )
{
	if ( dt <= 0.0f )
	{
		return;
	}
	const bool forcefieldsPowered = EpsGridManager::Get().AreForcefieldsPowered();
	for ( HullBreachState& w : windows_ )
	{
		if ( w.stage == HullBreachStage::Breached )
		{
			w.sealTimer = std::max( 0.0f, w.sealTimer - dt );
			if ( w.sealTimer <= 0.0f && forcefieldsPowered )
			{
				w.stage = HullBreachStage::Sealed;
				ZeroGSystem::Get().RegisterBreachHazard( w.id, w.origin, w.pullRadius, false );
			}
		}
	}
}

void HullBreachManager::ForceSeal( int id )
{
	for ( HullBreachState& w : windows_ )
	{
		if ( w.id == id )
		{
			w.sealTimer = 0.0f;
			w.stage = HullBreachStage::Sealed;
			ZeroGSystem::Get().RegisterBreachHazard( w.id, w.origin, w.pullRadius, false );
			return;
		}
	}
}

bool HullBreachManager::TryFieldRepairAt( const float origin[3], float amount, float maxRadius )
{
	if ( !origin || amount <= 0.0f )
	{
		return false;
	}
	HullBreachState* best = nullptr;
	float bestDistSq = maxRadius * maxRadius;
	for ( HullBreachState& w : windows_ )
	{
		if ( w.stage == HullBreachStage::Sealed )
		{
			continue;
		}
		if ( w.stage == HullBreachStage::Intact && w.health >= w.maxHealth )
		{
			continue;
		}
		const float dx = origin[0] - w.origin[0];
		const float dy = origin[1] - w.origin[1];
		const float dz = origin[2] - w.origin[2];
		const float d2 = dx * dx + dy * dy + dz * dz;
		if ( d2 <= bestDistSq )
		{
			bestDistSq = d2;
			best = &w;
		}
	}
	if ( !best )
	{
		return false;
	}
	if ( best->stage == HullBreachStage::Breached )
	{
		if ( !EpsGridManager::Get().AreForcefieldsPowered() )
		{
			return false;
		}
		best->sealTimer = std::max( 0.0f, best->sealTimer - amount * 0.1f );
		if ( best->sealTimer <= 0.0f || amount >= 100.0f )
		{
			best->sealTimer = 0.0f;
			best->stage = HullBreachStage::Sealed;
			ZeroGSystem::Get().RegisterBreachHazard( best->id, best->origin, best->pullRadius, false );
		}
		return true;
	}
	best->health = std::min( best->maxHealth, best->health + amount );
	if ( best->health > best->maxHealth * 0.65f )
	{
		best->stage = HullBreachStage::Intact;
	}
	return true;
}

bool HullBreachManager::ComputeVacuumPullAt( const float origin[3], float outVel[3] ) const
{
	if ( !outVel )
	{
		return false;
	}
	outVel[0] = outVel[1] = outVel[2] = 0.0f;
	if ( !origin )
	{
		return false;
	}
	bool pulled = false;
	for ( const HullBreachState& w : windows_ )
	{
		if ( w.stage != HullBreachStage::Breached || w.pullRadius <= 0.0f )
		{
			continue;
		}
		const float dx = w.origin[0] - origin[0];
		const float dy = w.origin[1] - origin[1];
		const float dz = w.origin[2] - origin[2];
		const float distSq = dx * dx + dy * dy + dz * dz;
		if ( distSq <= 1e-4f || distSq > w.pullRadius * w.pullRadius )
		{
			continue;
		}
		const float dist = std::sqrt( distSq );
		const float falloff = 1.0f - ( dist / w.pullRadius );
		const float speed = w.pullStrength * falloff;
		outVel[0] += ( dx / dist ) * speed;
		outVel[1] += ( dy / dist ) * speed;
		outVel[2] += ( dz / dist ) * speed;
		pulled = true;
	}
	return pulled;
}

const HullBreachState* HullBreachManager::GetWindow( int id ) const
{
	for ( const HullBreachState& w : windows_ )
	{
		if ( w.id == id )
		{
			return &w;
		}
	}
	return nullptr;
}

const std::vector<HullBreachState>& HullBreachManager::GetWindows() const
{
	return windows_;
}

void HullBreachManager::SerializeState( std::vector<uint8_t>& out ) const
{
	out.clear();
	const uint32_t count = static_cast<uint32_t>( windows_.size() );
	WritePod( out, count );
	for ( const HullBreachState& w : windows_ )
	{
		WritePod( out, w );
	}
}

bool HullBreachManager::DeserializeState( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	uint32_t count = 0;
	if ( !ReadPod( in, off, count ) || count > 4096u )
	{
		return false;
	}
	std::vector<HullBreachState> parsed;
	parsed.reserve( count );
	for ( uint32_t i = 0; i < count; ++i )
	{
		HullBreachState st;
		if ( !ReadPod( in, off, st ) )
		{
			return false;
		}
		parsed.push_back( st );
	}
	windows_ = std::move( parsed );
	for ( const HullBreachState& w : windows_ )
	{
		ZeroGSystem::Get().RegisterBreachHazard(
			w.id, w.origin, w.pullRadius, w.stage == HullBreachStage::Breached );
	}
	return true;
}

void HullBreachManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int count = static_cast<int>( windows_.size() );
	arc.ArchiveInteger( &count );
	if ( arc.Loading() )
	{
		count = std::clamp( count, 0, 4096 );
		windows_.resize( static_cast<size_t>( count ) );
	}
	for ( int i = 0; i < count; ++i )
	{
		HullBreachState& w = windows_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &w.id );
		arc.ArchiveFloat( &w.origin[0] );
		arc.ArchiveFloat( &w.origin[1] );
		arc.ArchiveFloat( &w.origin[2] );
		arc.ArchiveFloat( &w.health );
		arc.ArchiveFloat( &w.maxHealth );
		int st = static_cast<int>( w.stage );
		arc.ArchiveInteger( &st );
		if ( arc.Loading() )
		{
			w.stage = static_cast<HullBreachStage>( std::clamp( st, 0, 3 ) );
		}
		arc.ArchiveFloat( &w.sealTimer );
		arc.ArchiveFloat( &w.pullRadius );
		arc.ArchiveFloat( &w.pullStrength );
	}
	if ( arc.Loading() )
	{
		for ( const HullBreachState& w : windows_ )
		{
			ZeroGSystem::Get().RegisterBreachHazard(
				w.id, w.origin, w.pullRadius, w.stage == HullBreachStage::Breached );
		}
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE

static Event EV_HullBreach_Repair
(
	"repair",
	EV_DEFAULT,
	"F",
	"amount",
	"Repairs or field-seals the hull breach window."
);
static Event EV_HullBreach_Seal
(
	"seal",
	EV_DEFAULT,
	NULL,
	NULL,
	"Forces emergency forcefield seal on the hull breach window."
);
static Event EV_HullBreach_Breach
(
	"breach",
	EV_DEFAULT,
	NULL,
	NULL,
	"Immediately breaches the window."
);
static Event EV_HullBreach_PostSpawn
(
	"hullbreach_postspawn",
	EV_CODEONLY,
	NULL,
	NULL,
	"Registers hull breach window after spawnargs are applied."
);

class HullBreachWindow : public ScriptSlave
{
public:
	CLASS_PROTOTYPE( HullBreachWindow );

	HullBreachWindow();
	void PostSpawn( Event* ev );
	virtual void Think();
	void OnDamage( Event* ev );
	void OnKilled( Event* ev );
	void OnUse( Event* ev );
	void RepairEvent( Event* ev );
	void SealEvent( Event* ev );
	void BreachEvent( Event* ev );
	virtual void Archive( Archiver& arc );

private:
	Vector EffectiveOrigin() const;
	void SyncVisualStage( hz_sim::HullBreachStage st );
	hz_sim::HullBreachStage lastStage_ = hz_sim::HullBreachStage::Intact;
};

CLASS_DECLARATION( ScriptSlave, HullBreachWindow, "func_hull_breach" )
{
	{ &EV_HullBreach_PostSpawn, &HullBreachWindow::PostSpawn },
	{ &EV_Damage,               &HullBreachWindow::OnDamage },
	{ &EV_Killed,               &HullBreachWindow::OnKilled },
	{ &EV_Use,                  &HullBreachWindow::OnUse },
	{ &EV_HullBreach_Repair,    &HullBreachWindow::RepairEvent },
	{ &EV_HullBreach_Seal,      &HullBreachWindow::SealEvent },
	{ &EV_HullBreach_Breach,    &HullBreachWindow::BreachEvent },
	{ NULL, NULL }
};

HullBreachWindow::HullBreachWindow()
{
	if ( LoadingSavegame )
	{
		return;
	}
	takedamage = DAMAGE_YES;
	health = 100.0f;
	max_health = 100.0f;
	setContents( CONTENTS_SOLID | CONTENTS_USABLE );
	PostEvent( EV_HullBreach_PostSpawn, EV_POSTSPAWN );
}

Vector HullBreachWindow::EffectiveOrigin() const
{
	// Brush submodels without an origin brush report (0,0,0); fall back to centroid/bounds center.
	if ( origin.lengthSquared() >= 1e-2f )
	{
		return origin;
	}
	if ( centroid.lengthSquared() >= 1e-2f )
	{
		return centroid;
	}
	return ( absmin + absmax ) * 0.5f;
}

void HullBreachWindow::PostSpawn( Event* )
{
	if ( health <= 0.0f )
	{
		health = 100.0f;
	}
	max_health = health;
	const Vector eff = EffectiveOrigin();
	const float pos[3] = { eff.x, eff.y, eff.z };
	hz_sim::HullBreachManager::Get().RegisterWindow( entnum, pos, max_health );
	auto& deck = hz_sim::ShipDeckGraph::Get();
	deck.AttachBreach( deck.FindSectorAtPoint( pos ), entnum );
	turnThinkOn();
}

void HullBreachWindow::SyncVisualStage( hz_sim::HullBreachStage st )
{
	if ( st == lastStage_ )
	{
		return;
	}
	lastStage_ = st;
	switch ( st )
	{
	case hz_sim::HullBreachStage::Intact:
		clearCustomShader();
		setSolidType( SOLID_BSP );
		showModel();
		break;
	case hz_sim::HullBreachStage::Cracked:
		setCustomShader( "textures/common/fracture_small" );
		setSolidType( SOLID_BSP );
		showModel();
		Sound( "sound/chars/attrexian/attrex_glasspound1.wav", CHAN_BODY );
		break;
	case hz_sim::HullBreachStage::Breached:
		clearCustomShader();
		setSolidType( SOLID_NOT );
		hideModel();
		Sound( "sound/doors/sfa_glassdoor1.wav", CHAN_BODY );
		break;
	case hz_sim::HullBreachStage::Sealed:
		setCustomShader( "energy: forcefield" );
		setSolidType( SOLID_BSP );
		showModel();
		Sound( "sound/ships/enterprise/ent_forcefield.wav", CHAN_BODY );
		break;
	}
}

void HullBreachWindow::Think()
{
	ScriptSlave::Think();
	const hz_sim::HullBreachState* st = hz_sim::HullBreachManager::Get().GetWindow( entnum );
	if ( st )
	{
		SyncVisualStage( st->stage );
	}
}

void HullBreachWindow::OnDamage( Event* ev )
{
	const float dmgVal = ( ev->NumArgs() >= 1 ) ? ev->GetFloat( 1 ) : 25.0f;
	const Vector eff = EffectiveOrigin();
	const float pos[3] = { eff.x, eff.y, eff.z };
	auto& hb = hz_sim::HullBreachManager::Get();
	hb.RegisterWindow( entnum, pos, max_health );
	const hz_sim::HullBreachStage st = hb.ApplyDamage( entnum, dmgVal );
	if ( const hz_sim::HullBreachState* ws = hb.GetWindow( entnum ) )
	{
		health = ws->health;
	}
	SyncVisualStage( st );
}

void HullBreachWindow::OnKilled( Event* )
{
	const Vector eff = EffectiveOrigin();
	const float pos[3] = { eff.x, eff.y, eff.z };
	auto& hb = hz_sim::HullBreachManager::Get();
	hb.RegisterWindow( entnum, pos, max_health );
	SyncVisualStage( hb.ApplyDamage( entnum, max_health + 100.0f ) );
}

void HullBreachWindow::OnUse( Event* )
{
	const Vector eff = EffectiveOrigin();
	const float pos[3] = { eff.x, eff.y, eff.z };
	auto& hb = hz_sim::HullBreachManager::Get();
	hb.TryFieldRepairAt( pos, 40.0f, 128.0f );
	if ( const hz_sim::HullBreachState* st = hb.GetWindow( entnum ) )
	{
		health = st->health;
		SyncVisualStage( st->stage );
	}
}

void HullBreachWindow::RepairEvent( Event* ev )
{
	const float amount = ( ev->NumArgs() > 0 ) ? ev->GetFloat( 1 ) : 100.0f;
	const Vector eff = EffectiveOrigin();
	const float pos[3] = { eff.x, eff.y, eff.z };
	auto& hb = hz_sim::HullBreachManager::Get();
	hb.TryFieldRepairAt( pos, amount, 128.0f );
	if ( const hz_sim::HullBreachState* st = hb.GetWindow( entnum ) )
	{
		health = st->health;
		SyncVisualStage( st->stage );
	}
}

void HullBreachWindow::SealEvent( Event* )
{
	hz_sim::HullBreachManager::Get().ForceSeal( entnum );
	SyncVisualStage( hz_sim::HullBreachStage::Sealed );
}

void HullBreachWindow::BreachEvent( Event* )
{
	const Vector eff = EffectiveOrigin();
	const float pos[3] = { eff.x, eff.y, eff.z };
	auto& hb = hz_sim::HullBreachManager::Get();
	hb.RegisterWindow( entnum, pos, max_health );
	SyncVisualStage( hb.ApplyDamage( entnum, max_health + 100.0f ) );
}

void HullBreachWindow::Archive( Archiver& arc )
{
	ScriptSlave::Archive( arc );
	int st = static_cast<int>( lastStage_ );
	arc.ArchiveInteger( &st );
	if ( arc.Loading() )
	{
		lastStage_ = static_cast<hz_sim::HullBreachStage>( std::clamp( st, 0, 3 ) );
	}
}

#endif // HAZARD_SIM_MODULE
