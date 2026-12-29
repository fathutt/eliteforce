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

#include "hub_dialogue.h"
#include "progression_system.h"

#include <algorithm>

#ifdef HAZARD_SIM_MODULE
#include "archive.h"
#endif

namespace hz_sim
{

HubDialogueManager& HubDialogueManager::Get()
{
	static HubDialogueManager instance;
	return instance;
}

void HubDialogueManager::Reset()
{
	nodes_.clear();
	currentIdx_ = -1;
	lastVoiceAsset_.clear();
	lastLipsyncAsset_.clear();
}

void HubDialogueManager::RegisterNode( const HubDialogueNode& node )
{
	for ( HubDialogueNode& existing : nodes_ )
	{
		if ( existing.id == node.id )
		{
			existing = node;
			return;
		}
	}
	nodes_.push_back( node );
}

void HubDialogueManager::PlayNodeVoiceAndLipsync( const HubDialogueNode& node )
{
	lastVoiceAsset_ = node.voiceAsset;
	lastLipsyncAsset_ = node.lipsyncAsset;
#ifdef HAZARD_SIM_MODULE
	// Play pre-existing retail voice (.wav/.mp3) + .dfls lipsync only; never synthesize audio.
	if ( !node.voiceAsset.empty() && gi.Sound )
	{
		gi.Sound( nullptr, 0, CHAN_DIALOG, node.voiceAsset.c_str(), 1.0f, DEFAULT_MIN_DIST, 1.0f, qtrue );
	}
#endif
}

bool HubDialogueManager::StartDialogue( const std::string& nodeId )
{
	for ( size_t i = 0; i < nodes_.size(); ++i )
	{
		if ( nodes_[i].id == nodeId )
		{
			currentIdx_ = static_cast<int>( i );
			PlayNodeVoiceAndLipsync( nodes_[i] );
			return true;
		}
	}
	return false;
}

bool HubDialogueManager::SelectChoice( int choiceIndex )
{
	if ( currentIdx_ < 0 || static_cast<size_t>( currentIdx_ ) >= nodes_.size() )
	{
		return false;
	}
	const HubDialogueNode& cur = nodes_[static_cast<size_t>( currentIdx_ )];
	if ( choiceIndex < 0 || static_cast<size_t>( choiceIndex ) >= cur.choices.size() )
	{
		return false;
	}
	const HubDialogueChoice& ch = cur.choices[static_cast<size_t>( choiceIndex )];
	if ( ch.unlockSquadPerkBit != 0u )
	{
		ProgressionSystem::Get().UnlockSquadPerk( ch.unlockSquadPerkBit );
	}
	if ( ch.nextNodeId.empty() )
	{
		EndDialogue();
		return true;
	}
	if ( !StartDialogue( ch.nextNodeId ) )
	{
		EndDialogue();
		return false;
	}
	return true;
}

void HubDialogueManager::EndDialogue()
{
	currentIdx_ = -1;
}

bool HubDialogueManager::IsActive() const
{
	return currentIdx_ >= 0 && static_cast<size_t>( currentIdx_ ) < nodes_.size();
}

const HubDialogueNode* HubDialogueManager::GetCurrentNode() const
{
	if ( !IsActive() )
	{
		return nullptr;
	}
	return &nodes_[static_cast<size_t>( currentIdx_ )];
}

const std::string& HubDialogueManager::GetLastVoiceAsset() const
{
	return lastVoiceAsset_;
}

const std::string& HubDialogueManager::GetLastLipsyncAsset() const
{
	return lastLipsyncAsset_;
}

void HubDialogueManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveInteger( &currentIdx_ );
	str lastV = lastVoiceAsset_.c_str();
	str lastL = lastLipsyncAsset_.c_str();
	arc.ArchiveString( &lastV );
	arc.ArchiveString( &lastL );
	if ( arc.Loading() )
	{
		lastVoiceAsset_ = lastV.c_str();
		lastLipsyncAsset_ = lastL.c_str();
	}

	int nodeCount = static_cast<int>( nodes_.size() );
	arc.ArchiveInteger( &nodeCount );
	if ( arc.Loading() )
	{
		nodes_.clear();
		if ( !arc.NoErrors() || nodeCount < 0 || nodeCount > 2048 )
		{
			if ( arc.NoErrors() )
			{
				arc.FileError( "HubDialogueManager::Archive: invalid nodeCount %d", nodeCount );
			}
			return;
		}
		nodes_.resize( static_cast<size_t>( nodeCount ) );
	}
	for ( int i = 0; i < nodeCount; ++i )
	{
		HubDialogueNode& n = nodes_[static_cast<size_t>( i )];
		str id = n.id.c_str();
		str spk = n.speaker.c_str();
		str prm = n.prompt.c_str();
		str vox = n.voiceAsset.c_str();
		str lip = n.lipsyncAsset.c_str();
		arc.ArchiveString( &id );
		arc.ArchiveString( &spk );
		arc.ArchiveString( &prm );
		arc.ArchiveString( &vox );
		arc.ArchiveString( &lip );
		if ( arc.Loading() )
		{
			n.id = id.c_str();
			n.speaker = spk.c_str();
			n.prompt = prm.c_str();
			n.voiceAsset = vox.c_str();
			n.lipsyncAsset = lip.c_str();
		}

		int choiceCount = static_cast<int>( n.choices.size() );
		arc.ArchiveInteger( &choiceCount );
		if ( arc.Loading() )
		{
			n.choices.clear();
			if ( !arc.NoErrors() || choiceCount < 0 || choiceCount > 64 )
			{
				if ( arc.NoErrors() )
				{
					arc.FileError( "HubDialogueManager::Archive: invalid choiceCount %d", choiceCount );
				}
				return;
			}
			n.choices.resize( static_cast<size_t>( choiceCount ) );
		}
		for ( int c = 0; c < choiceCount; ++c )
		{
			HubDialogueChoice& ch = n.choices[static_cast<size_t>( c )];
			str txt = ch.text.c_str();
			str nxt = ch.nextNodeId.c_str();
			arc.ArchiveString( &txt );
			arc.ArchiveString( &nxt );
			arc.ArchiveUnsigned( &ch.unlockSquadPerkBit );
			if ( arc.Loading() )
			{
				ch.text = txt.c_str();
				ch.nextNodeId = nxt.c_str();
			}
		}
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim
