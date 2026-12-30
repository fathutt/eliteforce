/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_FOCUS_INTERACTABLE_H
#define HZ_SIM_FOCUS_INTERACTABLE_H

#include "squad_command.h"

#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

// Kinds 1..7 intentionally match SquadContextKind so HUD visor UI-04 renders
// one unified contextual stream without overlapping prompts.
enum class FocusInteractKind : uint8_t
{
	None = 0,
	SquadRevive = 1,
	SquadHackRepair = 2,
	SquadSealBreach = 3,
	SquadEngage = 4,
	SquadHold = 5,
	SquadBreachDoor = 6,
	SquadPlaceEnhancer = 7,
	Use = 8,
	Talk = 9,
	TricorderScan = 10,
	TricorderRepair = 11,
	TricorderHack = 12,
	PhaserCut = 13,
	PhaserWeld = 14,
	MagLeap = 15,
};

enum FocusActionFlags : uint32_t
{
	FOCUS_ACT_NONE            = 0,
	FOCUS_ACT_USE_TALK        = ( 1u << 0 ),
	FOCUS_ACT_TRICORDER_SCAN  = ( 1u << 1 ),
	FOCUS_ACT_TRICORDER_REPAIR= ( 1u << 2 ),
	FOCUS_ACT_TRICORDER_HACK  = ( 1u << 3 ),
	FOCUS_ACT_PHASER_CUT      = ( 1u << 4 ),
	FOCUS_ACT_PHASER_WELD     = ( 1u << 5 ),
	FOCUS_ACT_SQUAD_ORDER     = ( 1u << 6 ),
	FOCUS_ACT_MAG_LEAP        = ( 1u << 7 ),
};

struct FocusInteractableEntry
{
	int entNum = -1;
	int deckNodeId = 0;
	float worldPos[3]{};
	float maxRange = 192.0f;
	uint32_t actionMask = FOCUS_ACT_NONE;
	FocusInteractKind primaryKind = FocusInteractKind::None;
	int progressPct = 0;
	bool active = true;
	bool isHackableTurret = false;
	char detailLabel[64]{};
};

struct FocusedTargetState
{
	bool valid = false;
	FocusInteractKind kind = FocusInteractKind::None;
	int entNum = -1;
	int deckNodeId = 0;
	float worldPos[3]{};
	uint32_t actionMask = FOCUS_ACT_NONE;
	int progressPct = 0;
	char detailLabel[64]{};
	float cooldownRemainingSec = 0.0f;
};

// Pillar 5: unified Triad interaction focus arbitrator feeding one clean
// contextual 3D marker stream to the right optical visor (UI-04).
class FocusInteractableManager
{
public:
	static FocusInteractableManager& Get();

	void Reset();
	void AutoPopulateFromWorld();
	void SyncFromShipDeckGraph();
	void RegisterInteractable( const FocusInteractableEntry& entry );
	void RegisterHackableTurret( int entNum, const float origin[3], float maxRange = 384.0f );
	void ClearHackableTurrets();
	void RemoveInteractable( int entNum );
	void SetProgress( int entNum, int progressPct );

	// Arbitrates player reticle focus across registered interactables, squad
	// priority targets, and equipped Triad tool (phaser / tricorder / PADD).
	FocusedTargetState ResolveFocus( const float eyePos[3],
									 const float viewFwd[3],
									 bool holdingTricorder,
									 bool holdingPhaser,
									 bool inZeroG,
									 float nowSec = -1.0f ) const;

	void SetCurrentFocus( const FocusedTargetState& state );
	const FocusedTargetState& GetCurrentFocus() const;
	int InteractableCount() const { return static_cast<int>( entries_.size() ); }
	void Archive( Archiver& arc );

private:
	std::vector<FocusInteractableEntry> entries_;
	FocusedTargetState current_{};
};

} // namespace hz_sim

#endif // HZ_SIM_FOCUS_INTERACTABLE_H
