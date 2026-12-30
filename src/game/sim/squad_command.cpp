/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#endif

#include "squad_command.h"
#include "combat_hit_pipeline.h"
#include "progression_system.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <vector>

#ifdef HAZARD_SIM_MODULE
#include "actor.h"
#include "archive.h"
#include "player.h"
#endif

namespace hz_sim
{
namespace
{

bool ContainsCaseInsensitive( const char* haystack, const char* needle )
{
	if ( !haystack || !needle || !*needle )
	{
		return false;
	}
	const size_t nlen = std::strlen( needle );
	for ( const char* p = haystack; *p; ++p )
	{
		size_t i = 0;
		while ( i < nlen && p[i] != '\0' )
		{
			const unsigned char ca = static_cast<unsigned char>( p[i] );
			const unsigned char cb = static_cast<unsigned char>( needle[i] );
			if ( std::tolower( ca ) != std::tolower( cb ) )
			{
				break;
			}
			++i;
		}
		if ( i == nlen )
		{
			return true;
		}
	}
	return false;
}

void CopyNameBounded( char ( &dst )[16], const char* src )
{
	std::memset( dst, 0, sizeof( dst ) );
	if ( !src )
	{
		return;
	}
	for ( size_t i = 0; i < sizeof( dst ) - 1 && src[i] != '\0'; ++i )
	{
		dst[i] = src[i];
	}
}

} // namespace

SquadCommandManager& SquadCommandManager::Get()
{
	static SquadCommandManager instance;
	return instance;
}

SquadRole SquadCommandManager::InferRoleFromName( const char* nameOrArchetype )
{
	if ( ContainsCaseInsensitive( nameOrArchetype, "chell" ) )
	{
		return SquadRole::Engineering;
	}
	if ( ContainsCaseInsensitive( nameOrArchetype, "jurot" ) )
	{
		return SquadRole::MedicalScience;
	}
	return SquadRole::Assault;
}

void SquadCommandManager::Reset()
{
	stance_ = SquadStance::FormUp;
	contextKind_ = SquadContextKind::None;
	contextPos_[0] = contextPos_[1] = contextPos_[2] = 0.0f;
	contextEntNum_ = -1;
	lastDispatchedSlot_ = -1;
	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		members_[i] = SquadMemberTelemetry{};
		runtime_[i] = SquadMemberRuntime{};
		comboReadyAtSec_[i] = -1e9f;
	}
	downed_ = PlayerDownedState{};
	rebindAccumSec_ = 0.0f;
}

bool SquadCommandManager::IsSlotAvailable( int slot ) const
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return false;
	}
	const SquadMemberRuntime& rt = runtime_[slot];
	return rt.active && !rt.downed && !rt.dead;
}

void SquadCommandManager::UpdateMemberStatusFlag( int slot )
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return;
	}
	const SquadMemberRuntime& rt = runtime_[slot];
	if ( rt.dead )
	{
		members_[slot].status = SQUAD_STATUS_DEAD;
	}
	else if ( rt.downed )
	{
		members_[slot].status = SQUAD_STATUS_DOWNED;
	}
	else if ( downed_.downed && downed_.reviverSlot == slot )
	{
		members_[slot].status = SQUAD_STATUS_REVIVING;
	}
	else if ( rt.scripted )
	{
		members_[slot].status = SQUAD_STATUS_SCRIPTED;
	}
	else if ( members_[slot].healthPct < 45 )
	{
		members_[slot].status = SQUAD_STATUS_INJURED;
	}
	else
	{
		members_[slot].status = SQUAD_STATUS_READY;
	}
}

void SquadCommandManager::SetStance( SquadStance stance )
{
	stance_ = stance;
	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		SquadMemberRuntime& rt = runtime_[i];
		if ( !rt.active || rt.dead || rt.downed )
		{
			continue;
		}
		if ( rt.scripted )
		{
			rt.hasDeferredOrder = true;
			rt.deferredStance = stance;
			if ( stance == SquadStance::Recall )
			{
				rt.deferredContext = SquadContextKind::None;
				rt.deferredTargetEntNum = -1;
			}
		}
		else
		{
			rt.activeStance = stance;
			if ( stance == SquadStance::Recall )
			{
				rt.activeContext = SquadContextKind::None;
				rt.orderTargetEntNum = -1;
			}
		}
	}
}

SquadStance SquadCommandManager::GetStance() const
{
	return stance_;
}

void SquadCommandManager::SetContextTarget( SquadContextKind kind, const float worldPos[3], int targetEntNum )
{
	contextKind_ = kind;
	contextEntNum_ = targetEntNum;
	if ( worldPos )
	{
		contextPos_[0] = worldPos[0];
		contextPos_[1] = worldPos[1];
		contextPos_[2] = worldPos[2];
	}
	else
	{
		contextPos_[0] = contextPos_[1] = contextPos_[2] = 0.0f;
	}
}

bool SquadCommandManager::HasPriorityContextTarget() const
{
	return contextKind_ != SquadContextKind::None;
}

SquadContextKind SquadCommandManager::GetContextKind() const
{
	return contextKind_;
}

void SquadCommandManager::GetContextTargetPos( float outPos[3] ) const
{
	if ( !outPos )
	{
		return;
	}
	outPos[0] = contextPos_[0];
	outPos[1] = contextPos_[1];
	outPos[2] = contextPos_[2];
}

int SquadCommandManager::GetContextTargetEntNum() const
{
	return contextEntNum_;
}

void SquadCommandManager::ClearContextTarget()
{
	contextKind_ = SquadContextKind::None;
	contextPos_[0] = contextPos_[1] = contextPos_[2] = 0.0f;
	contextEntNum_ = -1;
}

int SquadCommandManager::SelectSpecialistSlot( SquadContextKind kind ) const
{
	SquadRole preferred = SquadRole::Assault;
	switch ( kind )
	{
	case SquadContextKind::ReviveAlly:
		preferred = SquadRole::MedicalScience;
		break;
	case SquadContextKind::HackRepairConsole:
	case SquadContextKind::SealBreach:
	case SquadContextKind::PlaceEnhancer:
		preferred = SquadRole::Engineering;
		break;
	case SquadContextKind::BreachDoor:
	case SquadContextKind::EngageTarget:
	case SquadContextKind::HoldPosition:
	default:
		preferred = SquadRole::Assault;
		break;
	}

	int fallbackNonScripted = -1;
	int fallbackScriptedMatch = -1;
	int fallbackScriptedAny = -1;

	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		if ( !IsSlotAvailable( i ) )
		{
			continue;
		}
		const bool roleMatch = ( members_[i].role == preferred );
		if ( !runtime_[i].scripted )
		{
			if ( roleMatch )
			{
				return i;
			}
			if ( fallbackNonScripted < 0 )
			{
				fallbackNonScripted = i;
			}
		}
		else
		{
			if ( roleMatch && fallbackScriptedMatch < 0 )
			{
				fallbackScriptedMatch = i;
			}
			if ( fallbackScriptedAny < 0 )
			{
				fallbackScriptedAny = i;
			}
		}
	}

	if ( fallbackNonScripted >= 0 )
	{
		return fallbackNonScripted;
	}
	if ( fallbackScriptedMatch >= 0 )
	{
		return fallbackScriptedMatch;
	}
	if ( fallbackScriptedAny >= 0 )
	{
		return fallbackScriptedAny;
	}
	return -1;
}

int SquadCommandManager::SelectReviverSlot() const
{
	return SelectSpecialistSlot( SquadContextKind::ReviveAlly );
}

bool SquadCommandManager::ExecuteContextAction()
{
	if ( contextKind_ == SquadContextKind::None )
	{
		return false;
	}

	const int slot = SelectSpecialistSlot( contextKind_ );
	lastDispatchedSlot_ = slot;

	if ( slot < 0 )
	{
		return false;
	}

	SquadMemberRuntime& rt = runtime_[slot];
	if ( rt.scripted )
	{
		rt.hasDeferredOrder = true;
		rt.deferredStance = stance_;
		rt.deferredContext = contextKind_;
		rt.deferredPos[0] = contextPos_[0];
		rt.deferredPos[1] = contextPos_[1];
		rt.deferredPos[2] = contextPos_[2];
		rt.deferredTargetEntNum = contextEntNum_;
		UpdateMemberStatusFlag( slot );
		return true;
	}

	rt.activeContext = contextKind_;
	rt.orderPos[0] = contextPos_[0];
	rt.orderPos[1] = contextPos_[1];
	rt.orderPos[2] = contextPos_[2];
	rt.orderTargetEntNum = contextEntNum_;
	UpdateMemberStatusFlag( slot );
	return true;
}

int SquadCommandManager::GetLastDispatchedSlot() const
{
	return lastDispatchedSlot_;
}

void SquadCommandManager::SetMemberTelemetry( int slot, const SquadMemberTelemetry& info )
{
	if ( slot >= 0 && slot < kMaxSquadMembers )
	{
		members_[slot] = info;
		if ( !runtime_[slot].active && info.name[0] != '\0' )
		{
			runtime_[slot].active = true;
		}
		if ( info.status == SQUAD_STATUS_DOWNED )
		{
			runtime_[slot].downed = true;
		}
		else if ( info.status == SQUAD_STATUS_DEAD )
		{
			runtime_[slot].dead = true;
		}
	}
}

void SquadCommandManager::GetTelemetry( SquadMemberTelemetry out[kMaxSquadMembers] ) const
{
	if ( !out )
	{
		return;
	}
	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		out[i] = members_[i];
	}
}

void SquadCommandManager::AssignRosterMember( int slot, int entNum, const char* nameOrArchetype )
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return;
	}
	runtime_[slot] = SquadMemberRuntime{};
	runtime_[slot].entNum = entNum;
	runtime_[slot].active = ( entNum >= 0 );
#ifdef HAZARD_SIM_MODULE
	runtime_[slot].boundToLiveActor = ( entNum > 0 && entNum < MAX_GENTITIES &&
		g_entities[entNum].inuse && g_entities[entNum].entity &&
		g_entities[entNum].entity->isSubclassOf( Actor ) );
#endif
	runtime_[slot].activeStance = stance_;

	CopyNameBounded( members_[slot].name, nameOrArchetype );
	members_[slot].role = InferRoleFromName( nameOrArchetype );
	members_[slot].healthPct = 100;
	members_[slot].shieldPct = 100;
	UpdateMemberStatusFlag( slot );
}

void SquadCommandManager::ClearRosterMember( int slot )
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return;
	}
	if ( downed_.reviverSlot == slot )
	{
		downed_.reviverSlot = -1;
	}
	members_[slot] = SquadMemberTelemetry{};
	runtime_[slot] = SquadMemberRuntime{};
}

int SquadCommandManager::FindSlotByEntNum( int entNum ) const
{
	if ( entNum < 0 )
	{
		return -1;
	}
	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		if ( runtime_[i].active && runtime_[i].entNum == entNum )
		{
			return i;
		}
	}
	return -1;
}

const SquadMemberRuntime* SquadCommandManager::GetMemberRuntime( int slot ) const
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return nullptr;
	}
	return &runtime_[slot];
}

void SquadCommandManager::SetMemberScripted( int slot, bool scripted )
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return;
	}
	const bool wasScripted = runtime_[slot].scripted;
	runtime_[slot].scripted = scripted;
	if ( wasScripted && !scripted )
	{
		FlushDeferredOrder( slot );
	}
	UpdateMemberStatusFlag( slot );
}

bool SquadCommandManager::IsMemberScripted( int slot ) const
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return false;
	}
	return runtime_[slot].scripted;
}

bool SquadCommandManager::HasDeferredOrder( int slot ) const
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return false;
	}
	return runtime_[slot].hasDeferredOrder;
}

bool SquadCommandManager::FlushDeferredOrder( int slot )
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return false;
	}
	SquadMemberRuntime& rt = runtime_[slot];
	if ( !rt.hasDeferredOrder || rt.scripted || rt.dead || rt.downed )
	{
		return false;
	}
	rt.activeStance = rt.deferredStance;
	if ( rt.deferredContext != SquadContextKind::None )
	{
		rt.activeContext = rt.deferredContext;
		rt.orderPos[0] = rt.deferredPos[0];
		rt.orderPos[1] = rt.deferredPos[1];
		rt.orderPos[2] = rt.deferredPos[2];
		rt.orderTargetEntNum = rt.deferredTargetEntNum;
	}
	else if ( rt.deferredStance == SquadStance::Recall )
	{
		rt.activeContext = SquadContextKind::None;
		rt.orderTargetEntNum = -1;
	}
	rt.hasDeferredOrder = false;
	rt.deferredContext = SquadContextKind::None;
	rt.deferredTargetEntNum = -1;
	UpdateMemberStatusFlag( slot );
	return true;
}

void SquadCommandManager::SetMemberDowned( int slot, bool downed )
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return;
	}
	runtime_[slot].downed = downed;
	if ( downed )
	{
		members_[slot].healthPct = 0;
		if ( downed_.reviverSlot == slot )
		{
			downed_.reviverSlot = SelectReviverSlot();
			if ( downed_.reviverSlot >= 0 )
			{
				UpdateMemberStatusFlag( downed_.reviverSlot );
			}
		}
	}
	else if ( members_[slot].healthPct <= 0 )
	{
		members_[slot].healthPct = 45;
	}
	UpdateMemberStatusFlag( slot );
}

bool SquadCommandManager::IsMemberDowned( int slot ) const
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return false;
	}
	return runtime_[slot].downed;
}

void SquadCommandManager::SetMemberDead( int slot, bool dead )
{
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return;
	}
	runtime_[slot].dead = dead;
	if ( dead )
	{
		runtime_[slot].downed = false;
		members_[slot].healthPct = 0;
		members_[slot].shieldPct = 0;
		if ( downed_.reviverSlot == slot )
		{
			downed_.reviverSlot = SelectReviverSlot();
			if ( downed_.reviverSlot >= 0 )
			{
				UpdateMemberStatusFlag( downed_.reviverSlot );
			}
		}
	}
	UpdateMemberStatusFlag( slot );
}

bool SquadCommandManager::CanEnterPlayerDowned() const
{
	if ( downed_.downed || downed_.downedCount >= kMaxPlayerDownsBeforeGameOver )
	{
		return false;
	}
	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		if ( IsSlotAvailable( i ) )
		{
			return true;
		}
	}
	return false;
}

bool SquadCommandManager::EnterPlayerDowned()
{
	if ( !CanEnterPlayerDowned() )
	{
		return false;
	}
	downed_.downed = true;
	downed_.bleedoutFailed = false;
	downed_.maxBleedoutSec = kDefaultBleedoutSec;
	downed_.bleedoutSec = kDefaultBleedoutSec;
	downed_.downedCount += 1;
	downed_.reviverSlot = SelectReviverSlot();
	downed_.reviveProgressSec = 0.0f;
	if ( downed_.reviverSlot >= 0 )
	{
		UpdateMemberStatusFlag( downed_.reviverSlot );
	}
	return true;
}

bool SquadCommandManager::IsPlayerDowned() const
{
	return downed_.downed;
}

int SquadCommandManager::GetPlayerDownedCount() const
{
	return downed_.downedCount;
}

float SquadCommandManager::GetPlayerBleedoutSec() const
{
	return downed_.bleedoutSec;
}

int SquadCommandManager::GetPlayerBleedoutPct() const
{
	if ( !downed_.downed || downed_.maxBleedoutSec <= 0.0f )
	{
		return 0;
	}
	const float pct = ( downed_.bleedoutSec / downed_.maxBleedoutSec ) * 100.0f;
	return std::clamp( static_cast<int>( pct + 0.5f ), 0, 100 );
}

int SquadCommandManager::GetReviverSlot() const
{
	return downed_.reviverSlot;
}

int SquadCommandManager::GetReviverEntNum() const
{
	if ( downed_.reviverSlot < 0 || downed_.reviverSlot >= kMaxSquadMembers )
	{
		return -1;
	}
	return runtime_[downed_.reviverSlot].entNum;
}

bool SquadCommandManager::TickDownedAndRevive( float dt, bool reviverInRange )
{
	if ( !downed_.downed || dt <= 0.0f )
	{
		return false;
	}
	if ( downed_.reviverSlot < 0 || !IsSlotAvailable( downed_.reviverSlot ) )
	{
		downed_.reviverSlot = SelectReviverSlot();
		if ( downed_.reviverSlot < 0 )
		{
			downed_.downed = false;
			downed_.bleedoutFailed = true;
			downed_.bleedoutSec = 0.0f;
			return false;
		}
		UpdateMemberStatusFlag( downed_.reviverSlot );
	}

	if ( reviverInRange )
	{
		const float reviveSec = GetEffectiveReviveSec();
		downed_.reviveProgressSec += dt;
		if ( downed_.reviveProgressSec >= reviveSec )
		{
			const int prevSlot = downed_.reviverSlot;
			downed_.downed = false;
			downed_.bleedoutFailed = false;
			downed_.bleedoutSec = 0.0f;
			downed_.reviverSlot = -1;
			downed_.reviveProgressSec = 0.0f;
			if ( prevSlot >= 0 )
			{
				UpdateMemberStatusFlag( prevSlot );
			}
			return true;
		}
	}
	else
	{
		downed_.reviveProgressSec = std::max( 0.0f, downed_.reviveProgressSec - dt * 0.5f );
	}

	downed_.bleedoutSec = std::max( 0.0f, downed_.bleedoutSec - dt );
	if ( downed_.bleedoutSec <= 0.0f )
	{
		const int prevSlot = downed_.reviverSlot;
		downed_.downed = false;
		downed_.bleedoutFailed = true;
		downed_.reviverSlot = -1;
		downed_.reviveProgressSec = 0.0f;
		if ( prevSlot >= 0 )
		{
			UpdateMemberStatusFlag( prevSlot );
		}
	}
	return false;
}

float SquadCommandManager::GetEffectiveReviveSec() const
{
	return ProgressionSystem::Get().HasSquadPerk( SQUADPERK_JUROT_HYPO_FAST )
		? ( kHyposprayReviveSec * 0.6f )
		: kHyposprayReviveSec;
}

float SquadCommandManager::GetSquadDamageMultiplier( int slot ) const
{
	float mult = 1.0f;
	if ( slot < 0 || slot >= kMaxSquadMembers )
	{
		return mult;
	}
	const auto& prog = ProgressionSystem::Get();
	if ( members_[slot].role == SquadRole::Assault &&
		 ( prog.HasSquadPerk( SQUADPERK_KORBAN_BREACH ) || prog.HasSquadPerk( SQUADPERK_TELSIA_OVERWATCH ) ) )
	{
		mult += 0.15f;
	}
	else if ( members_[slot].role == SquadRole::Engineering &&
			  prog.HasSquadPerk( SQUADPERK_CHELL_EPS_OPTIMIZE ) )
	{
		mult += 0.10f;
	}
	return mult;
}

bool SquadCommandManager::DidPlayerBleedOut() const
{
	return downed_.bleedoutFailed;
}

void SquadCommandManager::ClearPlayerDownedState()
{
	const int prevSlot = downed_.reviverSlot;
	downed_.downed = false;
	downed_.bleedoutFailed = false;
	downed_.bleedoutSec = 0.0f;
	downed_.reviverSlot = -1;
	downed_.reviveProgressSec = 0.0f;
	if ( prevSlot >= 0 )
	{
		UpdateMemberStatusFlag( prevSlot );
	}
}

bool SquadCommandManager::OrderSquadComboAbility( SquadComboAbility ability,
												  int targetEntNum,
												  const float targetPos[3],
												  float nowSec )
{
	if ( targetEntNum < 0 )
	{
		return false;
	}

	int idx = -1;
	float cooldownSec = 0.0f;
	ComboPrimerKind primer = ComboPrimerKind::None;
	SquadRole preferredRole = SquadRole::Assault;

	switch ( ability )
	{
	case SquadComboAbility::ChellEpsOverload:
		idx = 0;
		cooldownSec = kChellComboCooldownSec;
		primer = ComboPrimerKind::EpsOverload;
		preferredRole = SquadRole::Engineering;
		break;
	case SquadComboAbility::JurotTachyonWave:
		idx = 1;
		cooldownSec = kJurotComboCooldownSec;
		primer = ComboPrimerKind::TachyonExpose;
		preferredRole = SquadRole::MedicalScience;
		break;
	case SquadComboAbility::KorbanSuppressFire:
		idx = 2;
		cooldownSec = kKorbanComboCooldownSec;
		primer = ComboPrimerKind::SuppressPin;
		preferredRole = SquadRole::Assault;
		break;
	default:
		return false;
	}

	if ( GetComboCooldownRemaining( ability, nowSec ) > 0.0f )
	{
		return false;
	}

	// If a roster is populated, ensure the requested specialist (if present) is not downed/dead.
	bool anyRosterActive = false;
	bool rolePresent = false;
	int dispatchSlot = -1;
	int fallbackSlot = -1;
	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		if ( !runtime_[i].active )
		{
			continue;
		}
		anyRosterActive = true;
		const bool roleMatches = ( members_[i].role == preferredRole );
		if ( roleMatches )
		{
			rolePresent = true;
		}
		if ( IsSlotAvailable( i ) )
		{
			if ( roleMatches && dispatchSlot < 0 )
			{
				dispatchSlot = i;
			}
			else if ( fallbackSlot < 0 )
			{
				fallbackSlot = i;
			}
		}
	}

	if ( anyRosterActive )
	{
		if ( rolePresent && dispatchSlot < 0 )
		{
			return false;
		}
		const int chosenSlot = ( dispatchSlot >= 0 ) ? dispatchSlot : fallbackSlot;
		if ( chosenSlot < 0 )
		{
			return false;
		}
		lastDispatchedSlot_ = chosenSlot;
		SquadMemberRuntime& rt = runtime_[chosenSlot];
		if ( !rt.scripted )
		{
			rt.activeContext = SquadContextKind::EngageTarget;
			rt.orderTargetEntNum = targetEntNum;
			if ( targetPos )
			{
				rt.orderPos[0] = targetPos[0];
				rt.orderPos[1] = targetPos[1];
				rt.orderPos[2] = targetPos[2];
			}
			UpdateMemberStatusFlag( chosenSlot );
		}
	}

	comboReadyAtSec_[idx] = nowSec + cooldownSec;
	detail::PrimeComboTargetShared( targetEntNum, primer, kDefaultComboPrimerDurationSec, nowSec );
	return true;
}

float SquadCommandManager::GetComboCooldownRemaining( SquadComboAbility ability, float nowSec ) const
{
	int idx = -1;
	switch ( ability )
	{
	case SquadComboAbility::ChellEpsOverload:
		idx = 0;
		break;
	case SquadComboAbility::JurotTachyonWave:
		idx = 1;
		break;
	case SquadComboAbility::KorbanSuppressFire:
		idx = 2;
		break;
	default:
		return 0.0f;
	}
	return std::max( 0.0f, comboReadyAtSec_[idx] - nowSec );
}

void SquadCommandManager::Tick( float dt )
{
	if ( dt <= 0.0f )
	{
		return;
	}
	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		if ( runtime_[i].active && !runtime_[i].scripted && runtime_[i].hasDeferredOrder )
		{
			FlushDeferredOrder( i );
		}
	}

#ifdef HAZARD_SIM_MODULE
	// Refresh live HP/dead/downed status directly from Actor entities so EF1 and
	// auto-bound teammates never freeze at 100% HP or miss falling/gib deaths.
	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		SquadMemberRuntime& rt = runtime_[i];
		if ( !rt.active || !rt.boundToLiveActor || rt.entNum < 0 || rt.entNum >= MAX_GENTITIES )
		{
			continue;
		}
		const gentity_t* ge = &g_entities[rt.entNum];
		if ( !ge->inuse || !ge->entity || !ge->entity->isSubclassOf( Actor ) )
		{
			if ( !rt.dead )
			{
				SetMemberDead( i, true );
			}
			continue;
		}

		Actor* mate = static_cast<Actor*>( ge->entity );
		const float maxHp = std::max( 1.0f, mate->max_health );
		members_[i].healthPct = std::clamp( static_cast<int>( ( mate->health / maxHp ) * 100.0f + 0.5f ), 0, 100 );

		const bool isDowned = mate->IsActorDowned();
		const bool isDead = ( mate->deadflag != DEAD_NO ) || ( mate->health <= 0.0f && !isDowned );
		if ( isDead )
		{
			if ( !rt.dead )
			{
				SetMemberDead( i, true );
			}
		}
		else if ( isDowned )
		{
			if ( !rt.downed )
			{
				SetMemberDowned( i, true );
			}
		}
		else
		{
			if ( rt.downed )
			{
				SetMemberDowned( i, false );
			}
			const bool scriptedNow = mate->IsScriptedPriorityLocked();
			if ( rt.scripted != scriptedNow )
			{
				SetMemberScripted( i, scriptedNow );
			}
			else
			{
				UpdateMemberStatusFlag( i );
			}
		}
	}

	// Periodically rebind empty slots or teammates left >4000u behind in an inactive stitched section.
	rebindAccumSec_ += dt;
	if ( rebindAccumSec_ >= 0.5f && !downed_.downed )
	{
		rebindAccumSec_ = 0.0f;
		Player* pl = GetPlayer( 0 );
		if ( pl )
		{
			constexpr float kStaleDistSq = 4000.0f * 4000.0f;
			constexpr float kBindRangeSq = 3500.0f * 3500.0f;
			int openSlots[kMaxSquadMembers]{};
			int openCount = 0;

			for ( int i = 0; i < kMaxSquadMembers; ++i )
			{
				const SquadMemberRuntime& rt = runtime_[i];
				if ( !rt.active || rt.entNum < 0 || rt.entNum >= MAX_GENTITIES )
				{
					openSlots[openCount++] = i;
					continue;
				}
				if ( !rt.boundToLiveActor )
				{
					continue;
				}
				const gentity_t* ge = &g_entities[rt.entNum];
				if ( !ge->inuse || !ge->entity || !ge->entity->isSubclassOf( Actor ) )
				{
					openSlots[openCount++] = i;
					continue;
				}
				const float distSq = ( ge->entity->origin - pl->origin ).lengthSquared();
				if ( distSq > kStaleDistSq )
				{
					openSlots[openCount++] = i;
				}
			}

			if ( openCount > 0 )
			{
				struct Candidate
				{
					Actor* actor = nullptr;
					float distSq = 0.0f;
				};
				std::vector<Candidate> cands;
				for ( int e = 1; e < globals.num_entities; ++e )
				{
					const gentity_t* ge = &g_entities[e];
					if ( !ge->inuse || !ge->entity || !ge->entity->isSubclassOf( Actor ) )
					{
						continue;
					}
					Actor* act = static_cast<Actor*>( ge->entity );
					if ( act->actortype != IS_TEAMMATE || act->deadflag != DEAD_NO || act->health <= 0.0f )
					{
						continue;
					}
					if ( FindSlotByEntNum( act->entnum ) >= 0 )
					{
						continue;
					}
					const float dSq = ( act->origin - pl->origin ).lengthSquared();
					if ( dSq <= kBindRangeSq )
					{
						cands.push_back( { act, dSq } );
					}
				}
				std::sort( cands.begin(), cands.end(),
						   []( const Candidate& a, const Candidate& b ) { return a.distSq < b.distSq; } );
				const int bindNum = std::min( openCount, static_cast<int>( cands.size() ) );
				for ( int k = 0; k < bindNum; ++k )
				{
					Actor* mate = cands[static_cast<size_t>( k )].actor;
					const int slot = openSlots[k];
					const char* label = mate->targetname.length()
						? mate->targetname.c_str()
						: ( mate->getArchetype().length() ? mate->getArchetype().c_str() : mate->model.c_str() );
					AssignRosterMember( slot, mate->entnum, label );
					const float maxHp = std::max( 1.0f, mate->max_health );
					members_[slot].healthPct = std::clamp( static_cast<int>( ( mate->health / maxHp ) * 100.0f + 0.5f ), 0, 100 );
					UpdateMemberStatusFlag( slot );
				}
			}
		}
	}
#endif
}

void SquadCommandManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int stanceInt = static_cast<int>( stance_ );
	int ctxInt = static_cast<int>( contextKind_ );
	arc.ArchiveInteger( &stanceInt );
	arc.ArchiveInteger( &ctxInt );
	arc.ArchiveFloat( &contextPos_[0] );
	arc.ArchiveFloat( &contextPos_[1] );
	arc.ArchiveFloat( &contextPos_[2] );
	arc.ArchiveInteger( &contextEntNum_ );
	arc.ArchiveInteger( &lastDispatchedSlot_ );
	if ( arc.Loading() )
	{
		stance_ = static_cast<SquadStance>( std::clamp( stanceInt, 0, 3 ) );
		contextKind_ = static_cast<SquadContextKind>( std::clamp( ctxInt, 0, 7 ) );
		for ( int i = 0; i < kMaxSquadMembers; ++i )
		{
			comboReadyAtSec_[i] = -1e9f;
		}
	}

	for ( int i = 0; i < kMaxSquadMembers; ++i )
	{
		str memberName = members_[i].name;
		int roleInt = static_cast<int>( members_[i].role );
		arc.ArchiveString( &memberName );
		arc.ArchiveInteger( &roleInt );
		arc.ArchiveInteger( &members_[i].healthPct );
		arc.ArchiveInteger( &members_[i].shieldPct );
		arc.ArchiveInteger( &members_[i].status );
		if ( arc.Loading() )
		{
			CopyNameBounded( members_[i].name, memberName.c_str() );
			members_[i].role = static_cast<SquadRole>( std::clamp( roleInt, 0, 2 ) );
		}

		SquadMemberRuntime& rt = runtime_[i];
		int defStance = static_cast<int>( rt.deferredStance );
		int defCtx = static_cast<int>( rt.deferredContext );
		int actStance = static_cast<int>( rt.activeStance );
		int actCtx = static_cast<int>( rt.activeContext );
		arc.ArchiveInteger( &rt.entNum );
		arc.ArchiveBool( &rt.active );
		arc.ArchiveBool( &rt.downed );
		arc.ArchiveBool( &rt.dead );
		arc.ArchiveBool( &rt.scripted );
		arc.ArchiveBool( &rt.hasDeferredOrder );
		arc.ArchiveInteger( &defStance );
		arc.ArchiveInteger( &defCtx );
		arc.ArchiveFloat( &rt.deferredPos[0] );
		arc.ArchiveFloat( &rt.deferredPos[1] );
		arc.ArchiveFloat( &rt.deferredPos[2] );
		arc.ArchiveInteger( &rt.deferredTargetEntNum );
		arc.ArchiveInteger( &actStance );
		arc.ArchiveInteger( &actCtx );
		arc.ArchiveFloat( &rt.orderPos[0] );
		arc.ArchiveFloat( &rt.orderPos[1] );
		arc.ArchiveFloat( &rt.orderPos[2] );
		arc.ArchiveInteger( &rt.orderTargetEntNum );
		if ( arc.Loading() )
		{
			rt.boundToLiveActor = ( rt.active && rt.entNum > 0 && rt.entNum < MAX_GENTITIES &&
				g_entities[rt.entNum].inuse && g_entities[rt.entNum].entity &&
				g_entities[rt.entNum].entity->isSubclassOf( Actor ) );
			rt.deferredStance = static_cast<SquadStance>( std::clamp( defStance, 0, 3 ) );
			rt.deferredContext = static_cast<SquadContextKind>( std::clamp( defCtx, 0, 7 ) );
			rt.activeStance = static_cast<SquadStance>( std::clamp( actStance, 0, 3 ) );
			rt.activeContext = static_cast<SquadContextKind>( std::clamp( actCtx, 0, 7 ) );
		}
	}

	arc.ArchiveBool( &downed_.downed );
	arc.ArchiveBool( &downed_.bleedoutFailed );
	arc.ArchiveFloat( &downed_.bleedoutSec );
	arc.ArchiveFloat( &downed_.maxBleedoutSec );
	arc.ArchiveInteger( &downed_.downedCount );
	arc.ArchiveInteger( &downed_.reviverSlot );
	arc.ArchiveFloat( &downed_.reviveProgressSec );
	if ( arc.Saving() || level.loadingSavegameVersion >= 13 )
	{
		for ( int i = 0; i < kMaxSquadMembers; ++i )
		{
			arc.ArchiveFloat( &comboReadyAtSec_[i] );
		}
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim
