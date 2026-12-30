/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// ARCH-04: Native C/POD bridge compiled inside hazard_game so src/server/hz_server.cpp
// depends solely on src/game/sim/sim_public.h without touching internal sim headers.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "player.h"
#include "inventoryitem.h"
#include "weapon_overheat.h"
#include "phaser_modes.h"
#include "borg_adapt.h"
#include "zerog_system.h"
#include "hull_breach.h"
#include "eps_grid.h"
#include "squad_command.h"
#include "progression_system.h"
#include "hub_dialogue.h"
#include "holodeck_sim.h"
#include "transporter_enhancer.h"
#include "cloak_system.h"
#include "dmg_cascade.h"
#include "ship_deck_graph.h"
#include "focus_interactable.h"
#include "ai_unified.h"
#include "actor_acting.h"
#include "combat_hit_pipeline.h"

static_assert( offsetof( gclient_t, ps ) == 0, "gclient_t::ps must remain at offset 0 for sim_public.h ABI" );
static_assert( HZ_SIM_PMF_LEVELEXIT == PMF_LEVELEXIT, "PMF_LEVELEXIT ABI mismatch" );
static_assert( HZ_SIM_PMF_ZOOM == PMF_ZOOM, "PMF_ZOOM ABI mismatch" );
static_assert( HZ_SIM_PMF_NIGHTVISION == PMF_NIGHTVISION, "PMF_NIGHTVISION ABI mismatch" );
static_assert( HZ_SIM_EF_CLOAK_ACTIVE == hz_sim::kEfCloakActive, "kEfCloakActive ABI mismatch" );
static_assert( HZ_SIM_EF_CLOAK_FLICKER == hz_sim::kEfCloakFlicker, "kEfCloakFlicker ABI mismatch" );
static_assert( HZ_SIM_EF_TACHYON_TAGGED == hz_sim::kEfTachyonTagged, "kEfTachyonTagged ABI mismatch" );
static_assert( HZ_SIM_EF_MAG_BOOTS_ACTIVE == hz_sim::kEfMagBootsActive, "kEfMagBootsActive ABI mismatch" );
static_assert( HZ_SIM_EF_SUIT_SHIELD == hz_sim::kEfSuitShieldActive, "kEfSuitShieldActive ABI mismatch" );
static_assert( HZ_SIM_EF_ACTOR_DOWNED == hz_sim::kEfActorDowned, "kEfActorDowned ABI mismatch" );

namespace
{

inline char LowerAsciiChar( char c )
{
	return ( c >= 'A' && c <= 'Z' ) ? static_cast<char>( c + ( 'a' - 'A' ) ) : c;
}

bool ContainsIcaseAscii( const char *hay, const char *needle )
{
	if ( !hay || !needle )
		return false;
	if ( !*needle )
		return true;
	for ( const char *p = hay; *p; ++p )
	{
		const char *h = p;
		const char *n = needle;
		while ( *h && *n && LowerAsciiChar( *h ) == LowerAsciiChar( *n ) )
		{
			++h;
			++n;
		}
		if ( !*n )
			return true;
	}
	return false;
}

bool EqualsIcaseAscii( const char *a, const char *b )
{
	if ( !a || !b )
		return false;
	while ( *a && *b )
	{
		if ( LowerAsciiChar( *a++ ) != LowerAsciiChar( *b++ ) )
			return false;
	}
	return *a == '\0' && *b == '\0';
}

std::string ToLowerStr( const char *s )
{
	if ( !s )
		return {};
	std::string out( s );
	for ( char &c : out )
		c = ( c == '\\' ) ? '/' : LowerAsciiChar( c );
	return out;
}

std::string PrettyItemName( const std::string &raw )
{
	std::string out;
	out.reserve( raw.size() + 8 );
	for ( size_t i = 0; i < raw.size(); ++i )
	{
		const char c = raw[i];
		if ( i > 0 && std::isupper( static_cast<unsigned char>( c ) ) &&
			 std::islower( static_cast<unsigned char>( raw[i - 1] ) ) )
		{
			out.push_back( ' ' );
		}
		out.push_back( c );
	}
	return out;
}

Weapon *FindPlayerActiveWeapon()
{
	Player *pl = GetPlayer( 0 );
	if ( !pl )
		return nullptr;
	if ( Weapon *w = pl->GetActiveWeapon( WEAPON_DUAL ) )
		return w;
	if ( Weapon *w = pl->GetActiveWeapon( WEAPON_RIGHT ) )
		return w;
	return pl->GetActiveWeapon( WEAPON_LEFT );
}

uint32_t ParseBitOrId( const char *tok, bool isPerk )
{
	if ( !tok || !*tok )
		return 0u;
	if ( std::isdigit( static_cast<unsigned char>( tok[0] ) ) )
		return static_cast<uint32_t>( std::strtoul( tok, nullptr, 0 ) );
	if ( !isPerk )
	{
		size_t cnt = 0;
		const auto *defs = hz_sim::ProgressionSystem::GetAllWeaponModules( cnt );
		for ( size_t k = 0; k < cnt; ++k )
		{
			if ( EqualsIcaseAscii( defs[k].id, tok ) || EqualsIcaseAscii( defs[k].name, tok ) )
				return defs[k].bit;
		}
	}
	else
	{
		size_t cnt = 0;
		const auto *defs = hz_sim::ProgressionSystem::GetAllOfficerPerks( cnt );
		for ( size_t k = 0; k < cnt; ++k )
		{
			if ( EqualsIcaseAscii( defs[k].id, tok ) || EqualsIcaseAscii( defs[k].name, tok ) )
				return defs[k].bit;
		}
	}
	return 0u;
}

int ParseEpsChannel( const char *s )
{
	if ( !s || !*s )
		return -1;
	if ( EqualsIcaseAscii( s, "forcefields" ) || EqualsIcaseAscii( s, "0" ) ) return 0;
	if ( EqualsIcaseAscii( s, "gravity" ) || EqualsIcaseAscii( s, "1" ) ) return 1;
	if ( EqualsIcaseAscii( s, "lighting" ) || EqualsIcaseAscii( s, "sensors" ) ||
		 EqualsIcaseAscii( s, "lightingsensors" ) || EqualsIcaseAscii( s, "2" ) ) return 2;
	if ( EqualsIcaseAscii( s, "turrets" ) || EqualsIcaseAscii( s, "medbays" ) ||
		 EqualsIcaseAscii( s, "turretsmedbays" ) || EqualsIcaseAscii( s, "3" ) ) return 3;
	return std::atoi( s );
}

} // namespace

extern "C"
{

void HzSim_ResetWeaponOverheat( void )
{
	hz_sim::WeaponOverheatSystem::Get().Reset();
}

int HzSim_HandleUseRisingEdge( const float eye[3], const float fwd[3], float nowSec )
{
	int interactKind = 8; // FocusInteractKind::Use default
	if ( !eye || !fwd )
		return interactKind;

	bool holdingTricorder = false;
	bool holdingPhaser = false;
	if ( Weapon *aw = FindPlayerActiveWeapon() )
	{
		const char *wName = aw->getName().c_str();
		holdingTricorder = ContainsIcaseAscii( wName, "tricorder" );
		holdingPhaser = ContainsIcaseAscii( wName, "phaser" );
	}
	const bool inZeroG = ( static_cast<int>( hz_sim::ZeroGSystem::Get().GetPlayerState().mode ) != 0 );
	const hz_sim::FocusedTargetState f = hz_sim::FocusInteractableManager::Get().ResolveFocus(
		eye, fwd, holdingTricorder, holdingPhaser, inZeroG, nowSec );
	if ( f.valid && f.kind != hz_sim::FocusInteractKind::None )
	{
		interactKind = static_cast<int>( f.kind );
		if ( f.kind == hz_sim::FocusInteractKind::TricorderHack && f.entNum > 0 )
		{
			hz_sim::UnifiedAiSystem::Get().HackTurretToFriendly( f.entNum, 45.0f );
		}
		else if ( f.deckNodeId > 0 )
		{
			hz_sim::DeckInteractResult useRes{};
			if ( hz_sim::ShipDeckGraph::Get().UseInteractiveNode( f.deckNodeId, nowSec, useRes ) )
			{
				if ( Player *pl = GetPlayer( 0 ) )
				{
					if ( useRes.healthGain > 0 )
						pl->health = std::min( pl->max_health, pl->health + static_cast<float>( useRes.healthGain ) );
					if ( useRes.armorGain > 0 )
						pl->SetArmorValue( std::min( 100, pl->GetArmorValue() + useRes.armorGain ) );
				}
			}
		}
	}
	return interactKind;
}

void HzSim_PollBorgPulses( HzSimBorgPulseOut *outPulse, int *outAdaptedWarn )
{
	if ( outPulse )
		std::memset( outPulse, 0, sizeof( *outPulse ) );
	if ( outAdaptedWarn )
		*outAdaptedWarn = 0;

	hz_sim::BorgSyncPulse pulse{};
	if ( hz_sim::BorgAdaptationManager::Get().ConsumeLastSyncPulse( pulse ) && outPulse )
	{
		outPulse->active = pulse.active ? 1 : 0;
		outPulse->origin[0] = pulse.origin[0];
		outPulse->origin[1] = pulse.origin[1];
		outPulse->origin[2] = pulse.origin[2];
		outPulse->radius = pulse.radius;
		outPulse->freqBand = pulse.freqBand;
	}
	if ( hz_sim::BorgAdaptationManager::Get().ConsumeShieldAdaptedWarn() && outAdaptedWarn )
		*outAdaptedWarn = 1;
}

int HzSim_HandleConsoleCommand( int argc, const char *const *argv, int levelTimeMs, int *outClearAdaptedWarn )
{
	if ( outClearAdaptedWarn )
		*outClearAdaptedWarn = 0;
	if ( argc <= 0 || !argv || !argv[0] )
		return 0;

	const char *cmd = argv[0];
	if ( EqualsIcaseAscii( cmd, "maglock" ) )
	{
		hz_sim::ZeroGSystem::Get().ToggleMagLock();
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "bash" ) || EqualsIcaseAscii( cmd, "melee_bash" ) )
	{
		if ( Player *pl = GetPlayer( 0 ) )
			pl->ExecuteKineticBash();
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "shield_discharge" ) )
	{
		if ( Player *pl = GetPlayer( 0 ) )
			pl->ExecuteShieldDischarge();
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "eva_dash" ) )
	{
		if ( Player *pl = GetPlayer( 0 ) )
			pl->ExecuteEvaDash();
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "overload_toss" ) )
	{
		Player *pl = GetPlayer( 0 );
		Weapon *w = FindPlayerActiveWeapon();
		if ( pl && w && pl->client )
		{
			const float eye[3] = {
				pl->origin.x,
				pl->origin.y,
				pl->origin.z + static_cast<float>( pl->viewheight )
			};
			float fwd[3] = {};
			AngleVectorsLeft( pl->client->ps.viewangles, fwd, nullptr, nullptr );
			const bool inVac = hz_sim::ZeroGSystem::Get().IsPointInVacuum( eye );
			hz_sim::ThermalCoreEvent ev{};
			hz_sim::WeaponOverheatSystem::Get().TryEjectThermalCore(
				w->getName().c_str(), w->GetThermalStateMutable(), eye, fwd, 560.0f, inVac, ev );
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "deck_alert" ) )
	{
		auto &deck = hz_sim::ShipDeckGraph::Get();
		if ( argc >= 2 && argv[1] )
		{
			const char *a = argv[1];
			if ( EqualsIcaseAscii( a, "normal" ) || EqualsIcaseAscii( a, "0" ) )
				deck.SetShipAlertMode( hz_sim::DeckAlertLevel::Normal );
			else if ( EqualsIcaseAscii( a, "yellow" ) || EqualsIcaseAscii( a, "1" ) )
				deck.SetShipAlertMode( hz_sim::DeckAlertLevel::Yellow );
			else if ( EqualsIcaseAscii( a, "red" ) || EqualsIcaseAscii( a, "2" ) )
				deck.SetShipAlertMode( hz_sim::DeckAlertLevel::Red );
			else if ( EqualsIcaseAscii( a, "blackout" ) || EqualsIcaseAscii( a, "3" ) )
				deck.SetShipAlertMode( hz_sim::DeckAlertLevel::Blackout );
			else if ( EqualsIcaseAscii( a, "blue" ) || EqualsIcaseAscii( a, "bluealert" ) || EqualsIcaseAscii( a, "4" ) )
				deck.SetShipAlertMode( hz_sim::DeckAlertLevel::BlueAlert );
			else
				deck.CycleShipAlertMode();
		}
		else
		{
			deck.CycleShipAlertMode();
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "deck_use" ) )
	{
		if ( Player *pl = GetPlayer( 0 ) )
		{
			const float pOrg[3] = { pl->origin.x, pl->origin.y, pl->origin.z };
			hz_sim::DeckInteractResult res{};
			const float nowSec = static_cast<float>( levelTimeMs ) * 0.001f;
			if ( hz_sim::ShipDeckGraph::Get().UseNearestInteractiveNode( pOrg, 140.0f, nowSec, res ) )
			{
				if ( res.healthGain > 0 )
					pl->health = std::min( pl->max_health, pl->health + static_cast<float>( res.healthGain ) );
				if ( res.armorGain > 0 )
					pl->SetArmorValue( std::min( 100, pl->GetArmorValue() + res.armorGain ) );
			}
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "holo_decoy" ) )
	{
		if ( Player *pl = GetPlayer( 0 ); pl && pl->client )
		{
			float fwd[3] = {};
			AngleVectorsLeft( pl->client->ps.viewangles, fwd, nullptr, nullptr );
			const float dPos[3] = {
				pl->origin.x + fwd[0] * 110.0f,
				pl->origin.y + fwd[1] * 110.0f,
				pl->origin.z
			};
			hz_sim::UnifiedAiSystem::Get().DeployHoloDecoy( dPos, pl->client->ps.viewangles[1], 10.0f );
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "hack_turret" ) )
	{
		if ( Player *pl = GetPlayer( 0 ) )
		{
			int bestEnt = -1;
			float bestDistSq = 320.0f * 320.0f;
			const int maxEnts = std::min( globals.num_entities, MAX_GENTITIES );
			for ( int i = 1; i < maxEnts; ++i )
			{
				gentity_t *ge = &g_entities[i];
				if ( !ge->inuse || !ge->entity )
					continue;
				const char *cn = ge->entity->getClassname();
				if ( !ContainsIcaseAscii( cn, "turret" ) &&
					 !ContainsIcaseAscii( cn, "sentry" ) &&
					 !ContainsIcaseAscii( cn, "drone" ) )
				{
					continue;
				}
				const float dx = ge->s.origin[0] - pl->origin.x;
				const float dy = ge->s.origin[1] - pl->origin.y;
				const float dz = ge->s.origin[2] - pl->origin.z;
				const float d2 = dx * dx + dy * dy + dz * dz;
				if ( d2 < bestDistSq )
				{
					bestDistSq = d2;
					bestEnt = i;
				}
			}
			if ( bestEnt > 0 )
				hz_sim::UnifiedAiSystem::Get().HackTurretToFriendly( bestEnt, 45.0f );
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "trans_turret" ) ||
		 EqualsIcaseAscii( cmd, "trans_supply" ) ||
		 EqualsIcaseAscii( cmd, "trans_blink" ) )
	{
		if ( Player *pl = GetPlayer( 0 ); pl && pl->client )
		{
			float fwd[3] = {};
			AngleVectorsLeft( pl->client->ps.viewangles, fwd, nullptr, nullptr );
			const float pOrg[3] = { pl->origin.x, pl->origin.y, pl->origin.z };
			const bool isBlink = EqualsIcaseAscii( cmd, "trans_blink" );
			const float dist = isBlink ? 520.0f : 180.0f;
			const float aimPos[3] = {
				pOrg[0] + fwd[0] * dist,
				pOrg[1] + fwd[1] * dist,
				pOrg[2]
			};
			auto act = hz_sim::TacticalTransportAction::BeamAutoTurret;
			if ( EqualsIcaseAscii( cmd, "trans_supply" ) )
				act = hz_sim::TacticalTransportAction::BeamSupplyCrate;
			else if ( isBlink )
				act = hz_sim::TacticalTransportAction::SiteToSiteBlink;
			hz_sim::TacticalTransportResult res{};
			const float nowSec = static_cast<float>( levelTimeMs ) * 0.001f;
			if ( hz_sim::TransporterEnhancerManager::Get().TriggerTacticalTransport(
					 act, pOrg, aimPos, pl->client->ps.viewangles[1], nowSec, res ) )
			{
				if ( act == hz_sim::TacticalTransportAction::BeamSupplyCrate )
					pl->health = std::min( pl->max_health, pl->health + res.healthRestored );
				else if ( act == hz_sim::TacticalTransportAction::SiteToSiteBlink )
					pl->setOrigin( Vector( res.targetPos[0], res.targetPos[1], res.targetPos[2] ) );
			}
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "squad_combo" ) )
	{
		if ( Player *pl = GetPlayer( 0 ); pl && pl->client )
		{
			auto ab = hz_sim::SquadComboAbility::ChellEpsOverload;
			if ( argc >= 2 && argv[1] )
			{
				if ( EqualsIcaseAscii( argv[1], "jurot" ) || EqualsIcaseAscii( argv[1], "tachyon" ) || EqualsIcaseAscii( argv[1], "2" ) )
					ab = hz_sim::SquadComboAbility::JurotTachyonWave;
				else if ( EqualsIcaseAscii( argv[1], "korban" ) || EqualsIcaseAscii( argv[1], "suppress" ) || EqualsIcaseAscii( argv[1], "3" ) )
					ab = hz_sim::SquadComboAbility::KorbanSuppressFire;
			}
			float fwd[3] = {};
			AngleVectorsLeft( pl->client->ps.viewangles, fwd, nullptr, nullptr );
			int bestEnt = -1;
			float bestScore = -1.0f;
			float bestPos[3] = { pl->origin.x + fwd[0] * 240.0f, pl->origin.y + fwd[1] * 240.0f, pl->origin.z + 40.0f };
			const int maxEnts = std::min( globals.num_entities, MAX_GENTITIES );
			for ( int i = 1; i < maxEnts; ++i )
			{
				gentity_t *ge = &g_entities[i];
				if ( !ge->inuse || !ge->entity || ge->entity->health <= 0.0f )
					continue;
				const float dx = ge->s.origin[0] - pl->origin.x;
				const float dy = ge->s.origin[1] - pl->origin.y;
				const float dz = ge->s.origin[2] - pl->origin.z;
				const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
				if ( dist < 16.0f || dist > 1024.0f )
					continue;
				const float dot = ( dx * fwd[0] + dy * fwd[1] + dz * fwd[2] ) / dist;
				if ( dot > 0.75f && dot > bestScore )
				{
					bestScore = dot;
					bestEnt = i;
					bestPos[0] = ge->s.origin[0];
					bestPos[1] = ge->s.origin[1];
					bestPos[2] = ge->s.origin[2];
				}
			}
			if ( bestEnt > 0 )
			{
				const float nowSec = static_cast<float>( levelTimeMs ) * 0.001f;
				hz_sim::SquadCommandManager::Get().OrderSquadComboAbility( ab, bestEnt, bestPos, nowSec );
			}
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "phaser_mode" ) )
	{
		if ( Weapon *w = FindPlayerActiveWeapon() )
		{
			if ( argc >= 2 && argv[1] )
			{
				const char *mArg = argv[1];
				int mode = static_cast<int>( hz_sim::PhaserMode::Kill );
				if ( EqualsIcaseAscii( mArg, "stun" ) || EqualsIcaseAscii( mArg, "0" ) ) mode = 0;
				else if ( EqualsIcaseAscii( mArg, "kill" ) || EqualsIcaseAscii( mArg, "1" ) ) mode = 1;
				else if ( EqualsIcaseAscii( mArg, "wide" ) || EqualsIcaseAscii( mArg, "widebeam" ) || EqualsIcaseAscii( mArg, "2" ) ) mode = 2;
				else if ( EqualsIcaseAscii( mArg, "overload" ) || EqualsIcaseAscii( mArg, "3" ) ) mode = 3;
				else mode = std::atoi( mArg ) & 3;
				w->SetPhaserMode( static_cast<hz_sim::PhaserMode>( mode ) );
			}
			else
			{
				w->CycleSpecialPhaserMode();
			}
			char buf[16];
			std::snprintf( buf, sizeof( buf ), "%d", static_cast<int>( w->GetPhaserMode() ) );
			if ( gi.cvar_set )
				gi.cvar_set( "hz_phaser_mode", buf );
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "remodulate" ) )
	{
		if ( Weapon *w = FindPlayerActiveWeapon() )
			w->Remodulate();
		if ( outClearAdaptedWarn )
			*outClearAdaptedWarn = 1;
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "squad_formup" ) || EqualsIcaseAscii( cmd, "squad_search" ) ||
		 EqualsIcaseAscii( cmd, "squad_secure" ) || EqualsIcaseAscii( cmd, "squad_recall" ) )
	{
		int stance = 0;
		if ( EqualsIcaseAscii( cmd, "squad_search" ) ) stance = 1;
		else if ( EqualsIcaseAscii( cmd, "squad_secure" ) ) stance = 2;
		else if ( EqualsIcaseAscii( cmd, "squad_recall" ) ) stance = 3;
		if ( Player *pl = GetPlayer( 0 ) )
			pl->SetSquadStanceCmd( stance );
		else
			hz_sim::SquadCommandManager::Get().SetStance( static_cast<hz_sim::SquadStance>( stance ) );
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "eps_alloc" ) && argc >= 3 && argv[1] && argv[2] )
	{
		auto &eps = hz_sim::EpsGridManager::Get();
		if ( EqualsIcaseAscii( argv[1], "delta" ) && argc >= 4 && argv[3] )
		{
			const int ch = ParseEpsChannel( argv[2] );
			const int d = std::atoi( argv[3] );
			if ( ch >= 0 && ch < 4 )
			{
				const auto chan = static_cast<hz_sim::EpsChannel>( ch );
				eps.SetChannelAllocation( chan, eps.GetChannelAllocation( chan ) + d );
			}
		}
		else
		{
			const int ch = ParseEpsChannel( argv[1] );
			const int mw = std::atoi( argv[2] );
			if ( ch >= 0 && ch < 4 )
				eps.SetChannelAllocation( static_cast<hz_sim::EpsChannel>( ch ), mw );
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "eps_profile" ) && argc >= 2 && argv[1] )
	{
		const int p = std::clamp( std::atoi( argv[1] ), 0, 3 );
		hz_sim::EpsGridManager::Get().ApplyProfile( static_cast<hz_sim::EpsProfile>( p ) );
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "eps_cycle" ) )
	{
		hz_sim::EpsGridManager::Get().CycleProfile();
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "prog_unlock_module" ) && argc >= 2 && argv[1] )
	{
		const uint32_t bit = ParseBitOrId( argv[1], false );
		if ( bit != 0u )
			hz_sim::ProgressionSystem::Get().PurchaseModule( bit );
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "prog_equip_module" ) && argc >= 2 && argv[1] )
	{
		const uint32_t bit = ParseBitOrId( argv[1], false );
		if ( bit != 0u )
		{
			auto &prog = hz_sim::ProgressionSystem::Get();
			const bool equip = ( argc >= 3 && argv[2] )
				? ( std::atoi( argv[2] ) != 0 )
				: !prog.IsModuleEquipped( bit );
			prog.EquipModule( bit, equip );
		}
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "prog_unlock_perk" ) && argc >= 2 && argv[1] )
	{
		const uint32_t bit = ParseBitOrId( argv[1], true );
		if ( bit != 0u )
			hz_sim::ProgressionSystem::Get().PurchasePerk( bit );
		return 1;
	}
	if ( EqualsIcaseAscii( cmd, "dialog_choice" ) && argc >= 2 && argv[1] )
	{
		const int idx = std::atoi( argv[1] );
		if ( idx < 0 )
			hz_sim::HubDialogueManager::Get().EndDialogue();
		else
			hz_sim::HubDialogueManager::Get().SelectChoice( idx );
		return 1;
	}
	return 0;
}

void HzSim_GetLevelFlags( int *outMissionFailed, int *outCinematic )
{
	if ( outMissionFailed )
		*outMissionFailed = ( level.mission_failed != qfalse ) ? 1 : 0;
	if ( outCinematic )
		*outCinematic = ( level.cinematic != qfalse ) ? 1 : 0;
}

unsigned int HzSim_InferFacialProfileFlags( const char *modelPath )
{
	return hz_sim::ActorActingManager::InferFacialProfileFlags( modelPath );
}

int HzSim_GetActorActingState( int entNum, HzSimActorActingOut *out )
{
	if ( !out )
		return 0;
	const auto *act = hz_sim::ActorActingManager::Get().FindActor( entNum );
	if ( !act )
		return 0;
	out->actingPose = static_cast<int>( act->actingPose );
	out->emotionTag = static_cast<int>( act->emotionTag );
	out->emotionWeight = act->emotionWeight;
	out->facialProfileFlags = act->facialProfileFlags;
	out->hasHandIk = act->hasHandIk ? 1 : 0;
	out->handIkSide = static_cast<int>( act->handIkSide );
	for ( int k = 0; k < 3; ++k )
	{
		out->handIkWorldPos[k] = act->handIkWorldPos[k];
		out->handIkWorldNormal[k] = act->handIkWorldNormal[k];
		out->gazeWorldPos[k] = act->gazeWorldPos[k];
	}
	out->lcarsTapRateHz = act->lcarsTapRateHz;
	out->hasGazeOverride = act->hasGazeOverride ? 1 : 0;
	return 1;
}

void HzSim_FillPlayerSimTelemetry( const HzSimPlayerQueryIn *in, HzSimPlayerTelemetryOut *out )
{
	if ( !in || !out )
		return;
	std::memset( out, 0, sizeof( *out ) );
	out->coolWinMin = 0.42f;
	out->coolWinMax = 0.66f;
	out->weaponMode = 1;
	out->o2Pct = 100.0f;
	out->magNormal[2] = 1.0f;
	out->sectorPressure = 1.0f;
	out->ctxMarkerScreenX = 0.5f;
	out->ctxMarkerScreenY = 0.5f;
	out->epsBudgetMW = 100;
	for ( int i = 0; i < 4; ++i )
		out->epsAlloc[i] = 25;

	if ( const hz_sim::ActiveWeaponThermalTelemetry therm = hz_sim::GetActiveWeaponThermal( GetPlayer( 0 ) ); therm.valid )
	{
		out->weaponHeat = therm.heat;
		out->weaponOverheated = ( therm.phase == static_cast<uint8_t>( hz_sim::ThermalPhase::Overheated ) ||
								  therm.phase == static_cast<uint8_t>( hz_sim::ThermalPhase::VentPenalty ) ) ? 1 : 0;
		if ( therm.phase == static_cast<uint8_t>( hz_sim::ThermalPhase::VentPenalty ) )
			out->weaponOverheatState = 2;
		else if ( therm.phase == static_cast<uint8_t>( hz_sim::ThermalPhase::Overheated ) )
			out->weaponOverheatState = 1;
		else
			out->weaponOverheatState = 0;
		out->weaponVentProgress = therm.ventProgress;
		out->coolWinMin = therm.coolWinMin;
		out->coolWinMax = therm.coolWinMax;
		out->weaponMode = static_cast<int>( therm.phaserMode );
		out->weaponFreqBand = therm.freqBand;
		out->inVacuum = therm.inVacuum ? 1 : 0;
	}

	{
		const auto &zg = hz_sim::ZeroGSystem::Get().GetPlayerState();
		out->zeroGMode = static_cast<int>( zg.mode );
		out->inVacuum = ( out->inVacuum != 0 || zg.inVacuum ) ? 1 : 0;
		out->o2Pct = zg.o2Pct;
		out->helmetSealed = ( zg.helmetSealed || out->inVacuum != 0 ) ? 1 : 0;
		hz_sim::ZeroGSystem::NormalizeOrUp( zg.magNormal, out->magNormal );
	}

	{
		const auto &deck = hz_sim::ShipDeckGraph::Get();
		out->deckAlertLevel = static_cast<int>( deck.GetAlertAtPoint( in->origin ) );
		out->sectorPressure = deck.GetPressureAtPoint( in->origin );

		const auto &decoy = hz_sim::UnifiedAiSystem::Get().GetActiveHoloDecoy();
		out->holoDecoyActive = decoy.active ? 1 : 0;
		for ( int k = 0; k < 3; ++k )
			out->holoDecoyPos[k] = decoy.pos[k];
		out->holoDecoyYaw = decoy.yawDeg;
		out->holoDecoyRemainingSec = decoy.active ? decoy.remainingSec : 0.0f;

		const auto &trans = hz_sim::TransporterEnhancerManager::Get();
		const auto &tur = trans.GetTacticalTurret();
		out->tacticalTurretActive = tur.active ? 1 : 0;
		for ( int k = 0; k < 3; ++k )
			out->tacticalTurretPos[k] = tur.pos[k];
		out->tacticalTurretYaw = tur.yawDeg;
		const auto &crate = trans.GetActiveSupplyCrate();
		out->supplyCrateActive = crate.active ? 1 : 0;
		for ( int k = 0; k < 3; ++k )
			out->supplyCratePos[k] = crate.pos[k];

		out->thermalCoreCooldownSec = hz_sim::WeaponOverheatSystem::Get().GetThermalCoreCooldownSec();
		const float snapNowSec = static_cast<float>( in->levelTimeMs ) * 0.001f;
		out->replicatorBuffRemainingSec = ( deck.GetReplicatorCoolBuffMult( snapNowSec ) > 1.01f ) ? 1.0f : 0.0f;

		const auto &crisis = hz_sim::ShipCrisisDirector::Get();
		const auto &tele = crisis.GetTelegraph();
		if ( crisis.GetPhase() == hz_sim::CrisisPhase::Telegraph )
		{
			out->crisisTelegraphKind = static_cast<int>( tele.pendingKind );
			out->crisisTelegraphSec = tele.remainingSec;
		}
	}

	{
		const auto &borg = hz_sim::BorgAdaptationManager::Get();
		const bool adapted = borg.HasShieldAdaptedWarn() ||
			( in->levelTimeMs < in->adaptedWarnExpireMs ) ||
			( in->weaponName && in->weaponName[0] &&
			  borg.IsAdaptedAt( in->weaponName, out->weaponFreqBand, in->origin ) );
		out->shieldAdaptedWarn = adapted ? 1 : 0;
	}

	{
		const auto &sq = hz_sim::SquadCommandManager::Get();
		hz_sim::SquadMemberTelemetry members[hz_sim::kMaxSquadMembers]{};
		sq.GetTelemetry( members );
		for ( int i = 0; i < 3; ++i )
		{
			std::snprintf( out->squadMembers[i].name, sizeof( out->squadMembers[i].name ), "%s", members[i].name );
			out->squadMembers[i].role = static_cast<int>( members[i].role );
			out->squadMembers[i].healthPct = members[i].healthPct;
			out->squadMembers[i].shieldPct = members[i].shieldPct;
			out->squadMembers[i].status = members[i].status;
		}
		out->squadStance = static_cast<int>( sq.GetStance() );
		out->downedBleedoutPct = sq.IsPlayerDowned() ? sq.GetPlayerBleedoutPct() : 0;

		const bool holdingTricorder = ContainsIcaseAscii( in->weaponName, "tricorder" );
		const bool holdingPhaser = ContainsIcaseAscii( in->weaponName, "phaser" );
		const hz_sim::FocusedTargetState focused = hz_sim::FocusInteractableManager::Get().ResolveFocus(
			in->eyePos, in->eyeFwd, holdingTricorder, holdingPhaser, out->zeroGMode != 0 );
		if ( focused.valid && focused.kind != hz_sim::FocusInteractKind::None )
		{
			out->ctxMarkerValid = 1;
			out->ctxMarkerKind = static_cast<int>( focused.kind );
			out->ctxMarkerPos[0] = focused.worldPos[0];
			out->ctxMarkerPos[1] = focused.worldPos[1];
			out->ctxMarkerPos[2] = focused.worldPos[2];
			out->focusProgressPct = focused.progressPct;
		}
		else
		{
			out->ctxMarkerKind = static_cast<int>( sq.GetContextKind() );
			out->ctxMarkerValid = ( sq.HasPriorityContextTarget() && out->ctxMarkerKind != 0 ) ? 1 : 0;
			if ( out->ctxMarkerValid )
				sq.GetContextTargetPos( out->ctxMarkerPos );
		}

		if ( out->ctxMarkerValid )
		{
			out->focusCooldownSec = focused.valid ? focused.cooldownRemainingSec : 0.0f;
			if ( focused.valid && focused.detailLabel[0] != '\0' )
			{
				if ( focused.cooldownRemainingSec > 0.1f )
					std::snprintf( out->useableHint, sizeof( out->useableHint ), "%s (%.0fs)",
								   focused.detailLabel, focused.cooldownRemainingSec );
				else
					std::snprintf( out->useableHint, sizeof( out->useableHint ), "%s", focused.detailLabel );
			}
			else
			{
				const char *hint = "";
				switch ( static_cast<hz_sim::FocusInteractKind>( out->ctxMarkerKind ) )
				{
				case hz_sim::FocusInteractKind::SquadRevive:        hint = "REVIVE"; break;
				case hz_sim::FocusInteractKind::SquadHackRepair:    hint = "REPAIR"; break;
				case hz_sim::FocusInteractKind::SquadSealBreach:    hint = "SEAL BREACH"; break;
				case hz_sim::FocusInteractKind::SquadEngage:        hint = "ENGAGE"; break;
				case hz_sim::FocusInteractKind::SquadHold:          hint = "HOLD"; break;
				case hz_sim::FocusInteractKind::SquadBreachDoor:    hint = "BREACH"; break;
				case hz_sim::FocusInteractKind::SquadPlaceEnhancer: hint = "ENHANCER"; break;
				case hz_sim::FocusInteractKind::Use:                hint = "USE"; break;
				case hz_sim::FocusInteractKind::Talk:               hint = "TALK"; break;
				case hz_sim::FocusInteractKind::TricorderScan:      hint = "SCAN"; break;
				case hz_sim::FocusInteractKind::TricorderRepair:    hint = "REPAIR"; break;
				case hz_sim::FocusInteractKind::TricorderHack:      hint = "HACK"; break;
				case hz_sim::FocusInteractKind::PhaserCut:          hint = "CUT"; break;
				case hz_sim::FocusInteractKind::PhaserWeld:         hint = "WELD"; break;
				case hz_sim::FocusInteractKind::MagLeap:            hint = "MAG-LEAP"; break;
				default: break;
				}
				std::snprintf( out->useableHint, sizeof( out->useableHint ), "%s", hint );
			}
			constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
			const float dx = out->ctxMarkerPos[0] - in->eyePos[0];
			const float dy = out->ctxMarkerPos[1] - in->eyePos[1];
			const float dz = out->ctxMarkerPos[2] - in->eyePos[2];
			const float zFwd = dx * in->eyeFwd[0] + dy * in->eyeFwd[1] + dz * in->eyeFwd[2];
			const float xRight = dx * in->eyeRight[0] + dy * in->eyeRight[1] + dz * in->eyeRight[2];
			const float yUp = dx * in->eyeUp[0] + dy * in->eyeUp[1] + dz * in->eyeUp[2];
			if ( zFwd > 1.0f )
			{
				const float tanHalfX = std::tan( std::clamp( in->fov, 30.0f, 140.0f ) * 0.5f * kDegToRad );
				const float tanHalfY = tanHalfX * 0.5625f;
				const float ndcX = xRight / ( zFwd * tanHalfX );
				const float ndcY = yUp / ( zFwd * tanHalfY );
				out->ctxMarkerScreenX = std::clamp( 0.5f + 0.5f * ndcX, 0.06f, 0.94f );
				out->ctxMarkerScreenY = std::clamp( 0.5f - 0.5f * ndcY, 0.08f, 0.92f );
			}
			else
			{
				out->ctxMarkerScreenX = ( xRight >= 0.0f ) ? 0.92f : 0.08f;
				out->ctxMarkerScreenY = 0.84f;
			}
		}
	}

	{
		const auto &eps = hz_sim::EpsGridManager::Get();
		out->epsBudgetMW = eps.GetBudgetMW();
		for ( int i = 0; i < 4; ++i )
			out->epsAlloc[i] = eps.GetChannelAllocation( static_cast<hz_sim::EpsChannel>( i ) );
		out->epsBlackout = eps.IsBlackout() ? 1 : 0;
	}

	{
		const auto &prog = hz_sim::ProgressionSystem::Get();
		out->techData = prog.GetResearchData( hz_sim::ResearchCategory::Tech );
		out->bioData = prog.GetResearchData( hz_sim::ResearchCategory::Bio );
		out->tactData = prog.GetResearchData( hz_sim::ResearchCategory::Tactical );
		out->unlockedModulesMask = prog.GetUnlockedModulesMask();
		out->equippedModulesMask = prog.GetEquippedModulesMask();
		out->perksMask = prog.GetPerksMask();
		out->squadPerksMask = prog.GetSquadPerksMask();
	}

	out->tachyonTargetsVisible = hz_sim::CloakSystemManager::Get().GetTachyonTaggedCount();
	out->enhancersPlaced = hz_sim::TransporterEnhancerManager::Get().GetPlacedCount();

	{
		const auto &dlg = hz_sim::HubDialogueManager::Get();
		out->dialogActive = dlg.IsActive() ? 1 : 0;
		if ( const auto *node = dlg.GetCurrentNode(); node && out->dialogActive )
		{
			std::snprintf( out->dialogSpeaker, sizeof( out->dialogSpeaker ), "%s", node->speaker.c_str() );
			std::snprintf( out->dialogPrompt, sizeof( out->dialogPrompt ), "%s", node->prompt.c_str() );
			out->dialogChoiceCount = std::min( 4, static_cast<int>( node->choices.size() ) );
			for ( int i = 0; i < out->dialogChoiceCount; ++i )
			{
				std::snprintf( out->dialogChoices[i], sizeof( out->dialogChoices[i] ), "%s",
							   node->choices[static_cast<size_t>( i )].text.c_str() );
			}
		}
	}

	{
		const auto &holo = hz_sim::HolodeckSimManager::Get();
		out->holoMode = static_cast<int>( holo.GetMode() );
		out->holoMalfunction = holo.IsMalfunction() ? 1 : 0;
	}

	out->missionFailed = ( level.mission_failed != qfalse ) ? 1 : 0;
}

int HzSim_GetEpsConduits( HzSimEpsConduitOut *out, int maxCount )
{
	if ( !out || maxCount <= 0 )
		return 0;
	std::vector<hz_sim::EpsConduitLink> links;
	hz_sim::ShipDeckGraph::Get().ExportEpsConduitLinks( links );
	const int n = std::min( static_cast<int>( links.size() ), maxCount );
	for ( int i = 0; i < n; ++i )
	{
		const auto &lnk = links[static_cast<size_t>( i )];
		for ( int k = 0; k < 3; ++k )
		{
			out[i].from[k] = lnk.from[k];
			out[i].to[k] = lnk.to[k];
		}
		out[i].powered = lnk.powered ? 1 : 0;
		out[i].kind = lnk.kind;
	}
	return n;
}

int HzSim_GetThermalCores( HzSimThermalCoreOut *out, int maxCount )
{
	if ( !out || maxCount <= 0 )
		return 0;
	const auto &cores = hz_sim::WeaponOverheatSystem::Get().GetActiveThermalCores();
	const int n = std::min( static_cast<int>( cores.size() ), maxCount );
	for ( int i = 0; i < n; ++i )
	{
		const auto &c = cores[static_cast<size_t>( i )];
		for ( int k = 0; k < 3; ++k )
			out[i].pos[k] = c.pos[k];
		out[i].fuseSec = c.fuseSec;
	}
	return n;
}

void HzSim_GetPlayerInventory( const char *activeWeaponName,
							   HzSimWeaponSlotOut *outWeapons, int maxWeapons, int *outWeaponCount,
							   int *outActiveWeaponIndex, unsigned int *outWeaponsMask,
							   HzSimInventorySlotOut *outInv, int maxInv, int *outInvCount )
{
	if ( outWeaponCount ) *outWeaponCount = 0;
	if ( outActiveWeaponIndex ) *outActiveWeaponIndex = -1;
	if ( outWeaponsMask ) *outWeaponsMask = 0u;
	if ( outInvCount ) *outInvCount = 0;

	Player *pl = GetPlayer( 0 );
	if ( !pl )
		return;

	struct RawWeaponEntry
	{
		int order = 0;
		int seq = 0;
		HzSimWeaponSlotOut slot{};
	};
	std::vector<RawWeaponEntry> rawWeapons;
	std::set<std::string> seenWeapons;
	std::unordered_map<std::string, int> invIndexByName;
	int invCount = 0;

	Item *cur = nullptr;
	const int invTotal = pl->NumInventoryItems();
	for ( int i = 0; i < invTotal; ++i )
	{
		cur = pl->NextItem( cur );
		if ( !cur )
			break;
		const std::string rawName = cur->getName().c_str();
		if ( rawName.empty() )
			continue;
		const std::string lowName = ToLowerStr( rawName.c_str() );
		const char *iconPath = "";
		const int iconIdx = cur->getIcon();
		if ( iconIdx > 0 && gi.getConfigstring )
		{
			const char *cs = gi.getConfigstring( CS_IMAGES + iconIdx );
			if ( cs )
				iconPath = cs;
		}

		if ( cur->isSubclassOf( Weapon ) )
		{
			if ( !seenWeapons.insert( lowName ).second )
				continue;
			Weapon *w = static_cast<Weapon *>( cur );
			RawWeaponEntry entry;
			entry.order = w->GetOrder();
			entry.seq = i;
			entry.slot.ammo = -1;
			entry.slot.maxAmmo = 0;
			std::snprintf( entry.slot.name, sizeof( entry.slot.name ), "%s", rawName.c_str() );
			const std::string pretty = PrettyItemName( rawName );
			std::snprintf( entry.slot.displayName, sizeof( entry.slot.displayName ), "%s", pretty.c_str() );
			std::snprintf( entry.slot.icon, sizeof( entry.slot.icon ), "%s", iconPath );
			entry.slot.active = ( pl->IsActiveWeapon( w ) != qfalse ) ? 1 : 0;
			entry.slot.available = ( ( w->HasAmmo( FIRE_MODE1 ) != qfalse ) ||
									 ( w->HasAmmo( FIRE_MODE2 ) != qfalse ) ||
									 ( w->GetUseNoAmmo() != qfalse ) ) ? 1 : 0;

			const str ammoType = w->GetAmmoType( FIRE_MODE1 );
			const int reqAmmo = w->GetRequiredAmmo( FIRE_MODE1 );
			const bool usesAmmo = ( reqAmmo > 0 ) && ( ammoType.length() > 0 ) &&
								  !EqualsIcaseAscii( ammoType.c_str(), "none" );
			if ( usesAmmo )
			{
				const int clipSz = w->GetClipSize( FIRE_MODE1 );
				const int res = std::max( 0, pl->AmmoCount( ammoType ) );
				const int resMax = std::max( 0, pl->MaxAmmoCount( ammoType ) );
				if ( clipSz > 0 )
				{
					const int clip = std::max( 0, w->ClipAmmo( FIRE_MODE1 ) );
					entry.slot.ammo = ( res > 0 ) ? ( clip + res ) : clip;
					entry.slot.maxAmmo = ( resMax > 0 ) ? ( clipSz + resMax ) : clipSz;
				}
				else
				{
					entry.slot.ammo = res;
					entry.slot.maxAmmo = resMax;
				}
			}
			rawWeapons.push_back( entry );
		}
		else if ( cur->isSubclassOf( InventoryItem ) && outInv && maxInv > 0 )
		{
			const int amt = std::max( 1, static_cast<int>( std::lround( cur->getAmount() ) ) );
			if ( auto it = invIndexByName.find( lowName ); it != invIndexByName.end() )
			{
				outInv[it->second].count += amt;
			}
			else if ( invCount < maxInv )
			{
				invIndexByName[lowName] = invCount;
				HzSimInventorySlotOut &dst = outInv[invCount++];
				std::memset( &dst, 0, sizeof( dst ) );
				std::snprintf( dst.name, sizeof( dst.name ), "%s", rawName.c_str() );
				std::snprintf( dst.icon, sizeof( dst.icon ), "%s", iconPath );
				dst.count = amt;
			}
		}
	}

	std::stable_sort( rawWeapons.begin(), rawWeapons.end(),
		[]( const RawWeaponEntry &a, const RawWeaponEntry &b ) {
			const int ao = ( a.order > 0 ) ? a.order : 10000;
			const int bo = ( b.order > 0 ) ? b.order : 10000;
			if ( ao != bo )
				return ao < bo;
			return a.seq < b.seq;
		} );

	int wepCount = 0;
	int activeIdx = -1;
	unsigned int mask = 0u;
	if ( outWeapons && maxWeapons > 0 )
	{
		wepCount = std::min( static_cast<int>( rawWeapons.size() ), maxWeapons );
		for ( int wi = 0; wi < wepCount; ++wi )
		{
			outWeapons[wi] = rawWeapons[static_cast<size_t>( wi )].slot;
			mask |= ( 1u << static_cast<unsigned int>( wi + 1 ) );
			if ( outWeapons[wi].active && activeIdx < 0 )
				activeIdx = wi;
		}
		if ( activeIdx < 0 && activeWeaponName && activeWeaponName[0] )
		{
			for ( int wi = 0; wi < wepCount; ++wi )
			{
				if ( EqualsIcaseAscii( outWeapons[wi].name, activeWeaponName ) )
				{
					outWeapons[wi].active = 1;
					activeIdx = wi;
					break;
				}
			}
		}
	}

	if ( outWeaponCount ) *outWeaponCount = wepCount;
	if ( outActiveWeaponIndex ) *outActiveWeaponIndex = activeIdx;
	if ( outWeaponsMask ) *outWeaponsMask = mask;
	if ( outInvCount ) *outInvCount = invCount;
}

int HzSim_DrainDmgPanelEvents( HzSimDmgPanelEventOut *out, int maxCount )
{
	std::vector<hz_sim::DmgPanelEvent> evs;
	hz_sim::DmgCascadeManager::Get().PopPendingExtinguishEvents( evs );
	if ( !out || maxCount <= 0 )
		return 0;
	const int n = std::min( static_cast<int>( evs.size() ), maxCount );
	for ( int i = 0; i < n; ++i )
	{
		out[i].origin[0] = evs[static_cast<size_t>( i )].origin[0];
		out[i].origin[1] = evs[static_cast<size_t>( i )].origin[1];
		out[i].origin[2] = evs[static_cast<size_t>( i )].origin[2];
		out[i].radius = evs[static_cast<size_t>( i )].radius;
	}
	return n;
}

int HzSim_GetHullBreaches( HzSimHullBreachOut *out, int maxCount )
{
	if ( !out || maxCount <= 0 )
		return 0;
	const auto &windows = hz_sim::HullBreachManager::Get().GetWindows();
	const int n = std::min( static_cast<int>( windows.size() ), maxCount );
	for ( int i = 0; i < n; ++i )
	{
		const auto &w = windows[static_cast<size_t>( i )];
		out[i].id = w.id;
		out[i].origin[0] = w.origin[0];
		out[i].origin[1] = w.origin[1];
		out[i].origin[2] = w.origin[2];
		out[i].stage = static_cast<int>( w.stage );
		out[i].pullRadius = w.pullRadius;
	}
	return n;
}

int HzSim_GetNavHazards( HzSimNavHazardOut *out, int maxCount )
{
	if ( !out || maxCount <= 0 )
		return 0;
	int count = 0;
	for ( const auto &uh : hz_sim::UnifiedAiSystem::Get().GetHazards() )
	{
		if ( count >= maxCount )
			break;
		if ( !uh.active || uh.radius <= 1.0f )
			continue;
		HzSimNavHazardOut &z = out[count++];
		z.origin[0] = uh.origin[0];
		z.origin[1] = uh.origin[1];
		z.origin[2] = uh.origin[2];
		z.radius = uh.radius;
		z.costMultiplier = std::max( 1.5f, uh.costMultiplier );
		z.isBreach = 0;
	}
	std::vector<hz_sim::BreachHazardSphere> hazards;
	hz_sim::ZeroGSystem::Get().GetActiveBreachHazards( hazards );
	for ( const auto &bh : hazards )
	{
		if ( count >= maxCount )
			break;
		if ( !bh.active || bh.radius <= 1.0f )
			continue;
		HzSimNavHazardOut &z = out[count++];
		z.origin[0] = bh.origin[0];
		z.origin[1] = bh.origin[1];
		z.origin[2] = bh.origin[2];
		z.radius = bh.radius;
		z.costMultiplier = 10.0f;
		z.isBreach = 1;
	}
	return count;
}

} // extern "C"
