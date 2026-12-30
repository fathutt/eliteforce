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

#include "hub_schedule.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

#ifdef HAZARD_SIM_MODULE
#include "archive.h"
#include "campaign_mechanics.h"
#include "hub_dialogue.h"
#include "level.h"
#include "progression_system.h"
#include "zerog_system.h"
#endif

namespace hz_sim
{

HubScheduleManager& HubScheduleManager::Get()
{
	static HubScheduleManager instance;
	return instance;
}

void HubScheduleManager::Reset()
{
	episode_ = 0;
	redAlert_ = false;
	entries_.clear();
}

void HubScheduleManager::SetEpisode( int episode )
{
	episode_ = episode;
}

int HubScheduleManager::GetEpisode() const
{
	return episode_;
}

void HubScheduleManager::SetRedAlert( bool redAlert )
{
	redAlert_ = redAlert;
}

bool HubScheduleManager::IsRedAlert() const
{
	return redAlert_;
}

void HubScheduleManager::AddEntry( const HubCrewScheduleEntry& entry )
{
	entries_.push_back( entry );
}

std::vector<HubCrewScheduleEntry> HubScheduleManager::GetActiveEntries() const
{
	std::vector<HubCrewScheduleEntry> out;
	for ( const HubCrewScheduleEntry& e : entries_ )
	{
		if ( e.episode == episode_ )
		{
			out.push_back( e );
		}
	}
	return out;
}

std::string HubScheduleManager::GetEffectiveActionForNpc( const std::string& npcId, bool breachOverride ) const
{
	for ( const HubCrewScheduleEntry& e : entries_ )
	{
		if ( e.episode == episode_ && e.npcId == npcId )
		{
			if ( redAlert_ || breachOverride )
			{
				return e.alertAction.empty() ? std::string( "alert_cover" ) : e.alertAction;
			}
			return e.smartObject;
		}
	}
	return ( redAlert_ || breachOverride ) ? std::string( "alert_cover" ) : std::string();
}

int HubScheduleManager::LoadFromScriptText( const char* text )
{
	if ( !text )
	{
		return 0;
	}
	int added = 0;
	std::istringstream iss( text );
	std::string line;
	while ( std::getline( iss, line ) )
	{
		const size_t hashPos = line.find( '#' );
		if ( hashPos != std::string::npos )
		{
			line.erase( hashPos );
		}
		const size_t slashPos = line.find( "//" );
		if ( slashPos != std::string::npos )
		{
			line.erase( slashPos );
		}
		std::istringstream ls( line );
		std::string tok0;
		if ( !( ls >> tok0 ) || tok0 == "{" || tok0 == "}" || tok0[0] == '@' )
		{
			continue;
		}
		HubCrewScheduleEntry entry;
		if ( tok0 == "entry" || tok0 == "schedule" )
		{
			if ( !( ls >> entry.npcId >> entry.episode >> entry.smartObject >> entry.alertAction ) )
			{
				continue;
			}
		}
		else
		{
			entry.npcId = tok0;
			if ( !( ls >> entry.episode >> entry.smartObject >> entry.alertAction ) )
			{
				continue;
			}
		}
		entries_.push_back( entry );
		++added;
	}
	return added;
}

bool HubScheduleManager::LoadDefaultScript()
{
	entries_.clear();
#ifdef HAZARD_SIM_MODULE
	static constexpr const char* kCandidates[] = {
		"hub_schedule.dfscript",
		"scripts/hub_schedule.dfscript",
	};
	for ( const char* path : kCandidates )
	{
		void* buf = nullptr;
		const int len = gi.FS_ReadFile( path, &buf, qtrue );
		if ( len > 0 && buf )
		{
			std::string text( static_cast<const char*>( buf ), static_cast<size_t>( len ) );
			gi.FS_FreeFile( buf );
			LoadFromScriptText( text.c_str() );
			return true;
		}
		if ( buf )
		{
			gi.FS_FreeFile( buf );
		}
	}
#endif
	return false;
}

void HubScheduleManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveInteger( &episode_ );
	arc.ArchiveBool( &redAlert_ );
	int count = static_cast<int>( entries_.size() );
	arc.ArchiveInteger( &count );
	if ( arc.Loading() )
	{
		entries_.clear();
		if ( !arc.NoErrors() || count < 0 || count > 4096 )
		{
			if ( arc.NoErrors() )
			{
				arc.FileError( "HubScheduleManager::Archive: invalid count %d", count );
			}
			return;
		}
		entries_.resize( static_cast<size_t>( count ) );
	}
	for ( int i = 0; i < count; ++i )
	{
		HubCrewScheduleEntry& e = entries_[static_cast<size_t>( i )];
		str npc = e.npcId.c_str();
		str obj = e.smartObject.c_str();
		str alt = e.alertAction.c_str();
		arc.ArchiveString( &npc );
		arc.ArchiveInteger( &e.episode );
		arc.ArchiveString( &obj );
		arc.ArchiveString( &alt );
		if ( arc.Loading() )
		{
			e.npcId = npc.c_str();
			e.smartObject = obj.c_str();
			e.alertAction = alt.c_str();
		}
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE
namespace
{
Event EV_AmbientCrew_Division
(
	"division",
	EV_DEFAULT,
	"s",
	"divisionName",
	"Sets Starfleet division (command, operations, science) for ambient crew."
);
Event EV_AmbientCrew_Species
(
	"species",
	EV_DEFAULT,
	"s",
	"speciesName",
	"Sets species appearance preset for ambient crew."
);
Event EV_AmbientCrew_FacialPreset
(
	"facialpreset",
	EV_DEFAULT,
	"i",
	"presetIndex",
	"Sets Tier B facial appearance preset index."
);
Event EV_AmbientCrew_ScheduleId
(
	"scheduleid",
	EV_DEFAULT,
	"s",
	"npcId",
	"Sets HubScheduleManager npcId for this ambient crew member."
);
} // namespace

CLASS_DECLARATION( Actor, AmbientCrew, "AmbientCrew" )
{
	{ &EV_AmbientCrew_Division,     &AmbientCrew::SetDivision },
	{ &EV_AmbientCrew_Species,      &AmbientCrew::SetSpecies },
	{ &EV_AmbientCrew_FacialPreset, &AmbientCrew::SetFacialPreset },
	{ &EV_AmbientCrew_ScheduleId,   &AmbientCrew::SetScheduleId },
	{ &EV_Use,                      &AmbientCrew::UseCrew },
	{ NULL, NULL }
};

AmbientCrew::AmbientCrew()
{
	if ( LoadingSavegame )
	{
		return;
	}
	actortype = IS_CIVILIAN;
	edict->s.eFlags |= EF_FRIEND;
	SetActorFlag( ACTOR_FLAG_ALLOW_TALK, true );
	division_ = "operations";
	species_ = "human";
	facialPreset_ = 0;
	ApplyAppearanceVariation();
}

void AmbientCrew::ApplyAppearanceVariation()
{
	int divSkin = 0;
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
	if ( !Q_stricmp( division_.c_str(), "command" ) )
	{
		divSkin = 1;
		r = 1.0f; g = 0.72f; b = 0.68f;
	}
	else if ( !Q_stricmp( division_.c_str(), "science" ) )
	{
		divSkin = 2;
		r = 0.72f; g = 0.90f; b = 1.0f;
	}
	else
	{
		divSkin = 0;
		r = 1.0f; g = 0.92f; b = 0.72f;
	}
	int speciesOffset = 0;
	if ( !Q_stricmp( species_.c_str(), "vulcan" ) ) speciesOffset = 4;
	else if ( !Q_stricmp( species_.c_str(), "bajoran" ) ) speciesOffset = 8;
	else if ( !Q_stricmp( species_.c_str(), "bolian" ) ) speciesOffset = 12;

	edict->s.skinNum = divSkin + speciesOffset + ( facialPreset_ & 3 );
	const unsigned int cr = static_cast<unsigned int>( r * 255.0f ) & 0xFFu;
	const unsigned int cg = static_cast<unsigned int>( g * 255.0f ) & 0xFFu;
	const unsigned int cb = static_cast<unsigned int>( b * 255.0f ) & 0xFFu;
	edict->s.constantLight = cr | ( cg << 8 ) | ( cb << 16 ) | ( 16u << 24 );
}

void AmbientCrew::ScheduleDflsLipsync( const char* lipsyncAsset )
{
	if ( !lipsyncAsset || !*lipsyncAsset )
	{
		return;
	}
	char localized[MAX_QPATH];
	gi.LocalizeFilePath( lipsyncAsset, localized );
	int index = -1;
	int frameNumber = 0;
	float amplitude = 0.0f;
	while ( true )
	{
		const char* morphTarget = gi.GetNextMorphTarget( localized, &index, &frameNumber, &amplitude );
		if ( index == -1 || !morphTarget )
		{
			break;
		}
		float morphTime = std::max( 0.0f, static_cast<float>( frameNumber ) * ( 1.0f / LIP_SYNC_HZ ) - 2.0f * FRAMETIME );
		if ( !strnicmp( morphTarget, "emt_", 4 ) )
		{
			Event* ev = new Event( EV_Actor_SetEmotion );
			ev->AddString( morphTarget + 4 );
			PostEvent( ev, morphTime );
		}
		else
		{
			Event* ev = new Event( EV_Morph );
			ev->AddString( morphTarget );
			ev->AddFloat( amplitude );
			PostEvent( ev, morphTime );
		}
	}
}

void AmbientCrew::UseCrew( Event* )
{
	const std::string npcKey = scheduleId_.length()
		? std::string( scheduleId_.c_str() )
		: ( targetname.length() ? std::string( targetname.c_str() ) : std::string( division_.c_str() ) );
	const std::string nodeId = "hub_crew_" + npcKey;

	const auto& cm = hz_sim::CampaignMechanicsManager::Get();
	const char* canonMap = cm.ActiveSpec().canonicalMap ? cm.ActiveSpec().canonicalMap : "";
	const bool isVoyager = ( !Q_stricmp( canonMap, "uss_voyager" ) ) ||
						   ( strstr( level.mapname.c_str(), "voy" ) != nullptr ) ||
						   ( strstr( level.mapname.c_str(), "tour" ) != nullptr ) ||
						   ( strstr( level.mapname.c_str(), "_holodeck" ) != nullptr ) ||
						   ( strstr( level.mapname.c_str(), "brig" ) != nullptr );

	auto& hd = hz_sim::HubDialogueManager::Get();
	hz_sim::HubDialogueNode node;
	node.id = nodeId;
	node.speaker = npcKey;
	const char* voicePath = nullptr;
	const char* lipsyncPath = nullptr;
	if ( isVoyager )
	{
		node.prompt = "Reporting for duty on USS Voyager.";
		voicePath = "sound/vox_d/telsia/dn1/gravity.mp3";
		lipsyncPath = "lipsync/vox_d/telsia/dn1/gravity.dfls";
	}
	else
	{
		node.prompt = "Reporting for duty on the Enterprise-E.";
		voicePath = "loc/eng/sound/dialog/m7l1/jurot_welcome.mp3";
		lipsyncPath = "lipsync/dialog/m7l1/jurot_welcome.dfls";
		if ( gi.FS_ReadFile( voicePath, nullptr, qtrue ) <= 0 )
		{
			voicePath = "sound/vox_d/telsia/dn1/gravity.mp3";
			lipsyncPath = "lipsync/vox_d/telsia/dn1/gravity.dfls";
		}
	}
	node.voiceAsset = voicePath;
	node.lipsyncAsset = lipsyncPath;
	if ( !Q_stricmp( division_.c_str(), "engineering" ) || !Q_stricmp( division_.c_str(), "operations" ) )
	{
		node.choices.push_back( { "Authorize EPS routing calibration", "", hz_sim::SQUADPERK_CHELL_EPS_OPTIMIZE } );
	}
	else if ( !Q_stricmp( division_.c_str(), "science" ) )
	{
		node.choices.push_back( { "Share medical bio-scan protocol", "", hz_sim::SQUADPERK_JUROT_HYPO_FAST } );
	}
	else
	{
		node.choices.push_back( { "Coordinate breach security drill", "", hz_sim::SQUADPERK_TELSIA_OVERWATCH } );
	}
	node.choices.push_back( { "Carry on, crewman", "", 0u } );

	hd.RegisterNode( node );
	if ( hd.StartDialogue( nodeId ) )
	{
		ScheduleDflsLipsync( hd.GetLastLipsyncAsset().c_str() );
	}
}

void AmbientCrew::SetDivision( Event* ev )
{
	if ( ev->NumArgs() > 0 )
	{
		division_ = ev->GetString( 1 );
		ApplyAppearanceVariation();
	}
}

void AmbientCrew::SetSpecies( Event* ev )
{
	if ( ev->NumArgs() > 0 )
	{
		species_ = ev->GetString( 1 );
		ApplyAppearanceVariation();
	}
}

void AmbientCrew::SetFacialPreset( Event* ev )
{
	if ( ev->NumArgs() > 0 )
	{
		facialPreset_ = std::max( 0, ev->GetInteger( 1 ) );
		ApplyAppearanceVariation();
	}
}

void AmbientCrew::SetScheduleId( Event* ev )
{
	if ( ev->NumArgs() > 0 )
	{
		scheduleId_ = ev->GetString( 1 );
	}
}

void AmbientCrew::Think()
{
	Actor::Think();
	if ( deadflag )
	{
		return;
	}
	const std::string key = scheduleId_.length() ? std::string( scheduleId_.c_str() ) : std::string( targetname.c_str() );
	if ( key.empty() )
	{
		return;
	}
	const float pos[3] = { origin.x, origin.y, origin.z };
	const bool inBreach = hz_sim::ZeroGSystem::Get().IsPointInVacuum( pos );
	const std::string desired = hz_sim::HubScheduleManager::Get().GetEffectiveActionForNpc( key, inBreach );
	if ( !desired.empty() && std::string( lastScheduledAction_.c_str() ) != desired )
	{
		lastScheduledAction_ = desired.c_str();
		if ( animate && animate->HasAnim( desired.c_str() ) )
		{
			SetAnim( desired.c_str(), nullptr, legs );
		}
	}
}

void AmbientCrew::Archive( Archiver& arc )
{
	Actor::Archive( arc );
	arc.ArchiveString( &division_ );
	arc.ArchiveString( &species_ );
	arc.ArchiveString( &scheduleId_ );
	arc.ArchiveInteger( &facialPreset_ );
	arc.ArchiveString( &lastScheduledAction_ );
}
#endif
