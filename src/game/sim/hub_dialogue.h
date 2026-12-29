/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_HUB_DIALOGUE_H
#define HZ_SIM_HUB_DIALOGUE_H

#include <cstdint>
#include <string>
#include <vector>

class Archiver;

namespace hz_sim
{

struct HubDialogueChoice
{
	std::string text;
	std::string nextNodeId;
	uint32_t unlockSquadPerkBit = 0;
};

struct HubDialogueNode
{
	std::string id;
	std::string speaker;
	std::string prompt;
	std::string voiceAsset;
	std::string lipsyncAsset;
	std::vector<HubDialogueChoice> choices;
};

class HubDialogueManager
{
public:
	static HubDialogueManager& Get();

	void Reset();
	void RegisterNode( const HubDialogueNode& node );
	bool StartDialogue( const std::string& nodeId );
	bool SelectChoice( int choiceIndex );
	void EndDialogue();
	bool IsActive() const;
	const HubDialogueNode* GetCurrentNode() const;
	const std::string& GetLastVoiceAsset() const;
	const std::string& GetLastLipsyncAsset() const;
	void Archive( Archiver& arc );

private:
	void PlayNodeVoiceAndLipsync( const HubDialogueNode& node );

	std::vector<HubDialogueNode> nodes_;
	int currentIdx_ = -1;
	std::string lastVoiceAsset_;
	std::string lastLipsyncAsset_;
};

} // namespace hz_sim

#endif // HZ_SIM_HUB_DIALOGUE_H
