/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/squad_command.h"
#include "src/game/sim/cloak_system.h"
#include "src/game/sim/progression_system.h"
#include "src/game/sim/hub_schedule.h"
#include "src/game/sim/hub_dialogue.h"
#include "src/game/sim/holodeck_sim.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{

void Require( bool cond, const char* msg )
{
	if ( !cond )
	{
		std::fprintf( stderr, "FAILED: %s\n", msg );
		std::exit( 1 );
	}
}

bool Near( float a, float b, float eps = 0.001f )
{
	return std::fabs( a - b ) <= eps;
}

void TestSquadStancesRolesAndScriptedPriority()
{
	using namespace hz_sim;
	SquadCommandManager& sq = SquadCommandManager::Get();
	sq.Reset();

	sq.AssignRosterMember( 0, 10, "Chell" );
	sq.AssignRosterMember( 1, 11, "Jurot" );
	sq.AssignRosterMember( 2, 12, "Korban" );

	SquadMemberTelemetry tel[kMaxSquadMembers]{};
	sq.GetTelemetry( tel );
	Require( tel[0].role == SquadRole::Engineering, "Chell must infer Engineering role" );
	Require( tel[1].role == SquadRole::MedicalScience, "Jurot must infer MedicalScience role" );
	Require( tel[2].role == SquadRole::Assault, "Korban must infer Assault role" );
	Require( SquadCommandManager::InferRoleFromName( "Telsia" ) == SquadRole::Assault, "Telsia role" );
	Require( SquadCommandManager::InferRoleFromName( "Chang" ) == SquadRole::Assault, "Chang role" );

	// 4 instant stances
	sq.SetStance( SquadStance::FormUp );
	Require( sq.GetStance() == SquadStance::FormUp, "FormUp stance" );
	sq.SetStance( SquadStance::SearchAndDestroy );
	Require( sq.GetStance() == SquadStance::SearchAndDestroy, "SearchAndDestroy stance" );
	sq.SetStance( SquadStance::Secure );
	Require( sq.GetStance() == SquadStance::Secure, "Secure stance" );
	sq.SetStance( SquadStance::Recall );
	Require( sq.GetStance() == SquadStance::Recall, "Recall stance" );
	Require( sq.GetMemberRuntime( 0 )->activeStance == SquadStance::Recall, "Slot 0 stance updated" );

	// Contextual action specialist dispatch
	const float breachPos[3] = { 100.0f, 200.0f, 32.0f };
	sq.SetContextTarget( SquadContextKind::SealBreach, breachPos, 55 );
	Require( sq.ExecuteContextAction(), "SealBreach executes" );
	Require( sq.GetLastDispatchedSlot() == 0, "Engineering (Chell) handles SealBreach" );
	Require( sq.GetMemberRuntime( 0 )->activeContext == SquadContextKind::SealBreach, "Chell active context set" );

	const float doorPos[3] = { -64.0f, 128.0f, 0.0f };
	sq.SetContextTarget( SquadContextKind::BreachDoor, doorPos, 66 );
	Require( sq.ExecuteContextAction(), "BreachDoor executes" );
	Require( sq.GetLastDispatchedSlot() == 2, "Assault (Korban) handles BreachDoor" );

	// Soft SCRIPTED priority: stance queued on scripted member while free members update immediately
	sq.SetMemberScripted( 1, true );
	Require( sq.IsMemberScripted( 1 ), "Jurot marked scripted" );
	sq.SetStance( SquadStance::SearchAndDestroy );
	Require( sq.HasDeferredOrder( 1 ), "Stance deferred on scripted Jurot" );
	Require( sq.GetMemberRuntime( 1 )->activeStance == SquadStance::Recall, "Scripted Jurot active stance preserved" );
	Require( sq.GetMemberRuntime( 0 )->activeStance == SquadStance::SearchAndDestroy, "Free member updates stance" );

	// When a non-scripted squadmate is available, context falls back to available member rather than stalling
	const float allyPos[3] = { 12.0f, 24.0f, 0.0f };
	sq.SetContextTarget( SquadContextKind::ReviveAlly, allyPos, 77 );
	Require( sq.ExecuteContextAction(), "ReviveAlly falls back to available member when Jurot scripted" );
	Require( sq.GetLastDispatchedSlot() == 0, "Available slot 0 covers while slot 1 is scripted" );

	// When all members are scripted, specialist Jurot is selected and order queues until unscripted
	sq.SetMemberScripted( 0, true );
	sq.SetMemberScripted( 2, true );
	sq.SetContextTarget( SquadContextKind::ReviveAlly, allyPos, 77 );
	Require( sq.ExecuteContextAction(), "ReviveAlly queues onto specialist Jurot when all scripted" );
	Require( sq.GetLastDispatchedSlot() == 1, "Jurot chosen for ReviveAlly among scripted members" );
	Require( sq.HasDeferredOrder( 1 ), "Order queued while Jurot is SCRIPTED" );
	Require( sq.GetMemberRuntime( 1 )->activeContext == SquadContextKind::None, "Active context untouched while SCRIPTED" );

	// Ending SCRIPTED auto-flushes deferred stance and context order
	sq.SetMemberScripted( 1, false );
	Require( !sq.HasDeferredOrder( 1 ), "Deferred order flushed when SCRIPTED cleared" );
	Require( sq.GetMemberRuntime( 1 )->activeStance == SquadStance::SearchAndDestroy, "Deferred stance applied" );
	Require( sq.GetMemberRuntime( 1 )->activeContext == SquadContextKind::ReviveAlly, "Deferred context applied" );

	// Regression: deferred Recall while SCRIPTED clears deferredContext and clears activeContext on flush
	sq.SetMemberScripted( 1, true );
	sq.SetContextTarget( SquadContextKind::SealBreach, breachPos, 88 );
	sq.SetMemberScripted( 0, true );
	sq.SetMemberScripted( 2, true );
	sq.SetStance( SquadStance::Recall );
	Require( sq.HasDeferredOrder( 1 ), "Deferred Recall queued on scripted member" );
	sq.SetMemberScripted( 1, false );
	Require( sq.GetMemberRuntime( 1 )->activeStance == SquadStance::Recall, "Deferred Recall applied" );
	Require( sq.GetMemberRuntime( 1 )->activeContext == SquadContextKind::None, "Deferred Recall cleared activeContext on flush" );

	// Regression: ExecuteContextAction returns false when no roster members are available
	sq.Reset();
	sq.SetContextTarget( SquadContextKind::HoldPosition, breachPos, -1 );
	Require( !sq.ExecuteContextAction(), "ExecuteContextAction returns false when no active squadmates" );
}

void TestHyposprayReviveLoop()
{
	using namespace hz_sim;
	SquadCommandManager& sq = SquadCommandManager::Get();
	sq.Reset();

	sq.AssignRosterMember( 0, 10, "Chell" );
	sq.AssignRosterMember( 1, 11, "Jurot" );
	sq.AssignRosterMember( 2, 12, "Korban" );

	// 1st down -> revives via Jurot
	Require( sq.CanEnterPlayerDowned(), "Player can enter downed state on 1st down" );
	Require( sq.EnterPlayerDowned(), "EnterPlayerDowned succeeds" );
	Require( sq.IsPlayerDowned(), "Player is downed" );
	Require( sq.GetPlayerDownedCount() == 1, "Downed count == 1" );
	Require( sq.GetReviverSlot() == 1, "Medic Jurot selected as priority reviver" );
	Require( Near( sq.GetPlayerBleedoutSec(), kDefaultBleedoutSec ), "Bleedout starts at 25s" );

	// Regression: if active reviver dies mid-revive, replacement reviver telemetry updates to SQUAD_STATUS_REVIVING
	sq.SetMemberDead( 1, true );
	Require( sq.GetReviverSlot() == 0, "Replacement reviver selected when Jurot dies" );
	SquadMemberTelemetry postDeathTel[kMaxSquadMembers]{};
	sq.GetTelemetry( postDeathTel );
	Require( postDeathTel[1].status == SQUAD_STATUS_DEAD, "Dead reviver telemetry updated" );
	Require( postDeathTel[0].status == SQUAD_STATUS_REVIVING, "Replacement reviver telemetry reflects SQUAD_STATUS_REVIVING" );

	Require( !sq.TickDownedAndRevive( 1.0f, false ), "Not revived while reviver out of range" );
	Require( Near( sq.GetPlayerBleedoutSec(), 24.0f ), "Bleedout counts down" );
	Require( !sq.TickDownedAndRevive( 1.0f, true ), "Partial revive progress (1s / 2s)" );
	Require( sq.TickDownedAndRevive( 1.1f, true ), "Revived at 2s in range" );
	Require( !sq.IsPlayerDowned(), "No longer downed after revive" );

	// 2nd down -> revives via remaining squadmate
	Require( sq.CanEnterPlayerDowned(), "2nd down allowed" );
	Require( sq.EnterPlayerDowned(), "2nd down entered" );
	Require( sq.GetPlayerDownedCount() == 2, "Downed count == 2" );
	Require( sq.TickDownedAndRevive( 2.1f, true ), "2nd down revived" );

	// Regression: 3rd down (after 2 revives, downedCount == 2) triggers Game Over
	Require( !sq.CanEnterPlayerDowned(), "3rd down must not be allowed (2 revives max)" );
	Require( !sq.EnterPlayerDowned(), "EnterPlayerDowned fails on 3rd down" );

	// Bleedout expiry path
	sq.Reset();
	sq.AssignRosterMember( 0, 10, "Telsia" );
	Require( sq.EnterPlayerDowned(), "Fresh down enters" );
	sq.TickDownedAndRevive( 25.5f, false );
	Require( sq.DidPlayerBleedOut(), "Bleedout triggers fail after 25s" );
}

void TestCloakSystem()
{
	using namespace hz_sim;
	CloakSystemManager& clk = CloakSystemManager::Get();
	clk.Reset();

	clk.SetCloaked( 42, true );
	Require( clk.GetState( 42 ) == CloakState::Cloaked, "Entity starts Cloaked" );

	// Entity flags synced for M4 distortion/overlay
	int eFlags = 0;
	int renderfx = 0;
	float alpha = 1.0f;
	clk.SyncEntityFlags( 42, eFlags, renderfx, alpha );
	Require( ( eFlags & kEfCloakActive ) != 0, "kEfCloakActive set while cloaked" );
	Require( ( eFlags & kEfCloakFlicker ) == 0, "kEfCloakFlicker clear while steady" );

	// 2.5s flicker on damage, then returns to Cloaked
	clk.TriggerFlicker( 42, 2.5f );
	Require( clk.GetState( 42 ) == CloakState::Flickering, "Flicker state set" );
	clk.SyncEntityFlags( 42, eFlags, renderfx, alpha );
	Require( ( eFlags & kEfCloakFlicker ) != 0, "kEfCloakFlicker set during flicker" );
	clk.Tick( 2.6f );
	Require( clk.GetState( 42 ) == CloakState::Cloaked, "Returns to Cloaked after 2.5s flicker" );

	// 4.0s wide-beam decloak, then returns to Cloaked
	clk.TriggerWideBeamDecloak( 42, 4.0f );
	Require( clk.GetState( 42 ) == CloakState::Revealed, "Wide-beam reveals target" );
	// Regression: TriggerFlicker must NOT downgrade active Revealed state
	clk.TriggerFlicker( 42, 2.5f );
	Require( clk.GetState( 42 ) == CloakState::Revealed, "TriggerFlicker does not downgrade Revealed target" );
	clk.Tick( 3.0f );
	Require( clk.GetState( 42 ) == CloakState::Revealed, "Still revealed at 3.0s" );
	clk.Tick( 1.2f );
	Require( clk.GetState( 42 ) == CloakState::Cloaked, "Re-cloaks after 4.0s reveal" );

	// Timed tachyon tagging + count + flag bit
	clk.TriggerTachyonTag( 42, 5.0f );
	Require( clk.IsTachyonTagged( 42 ), "Entity is tachyon-tagged" );
	Require( clk.GetTachyonTaggedCount() == 1, "Tachyon-tagged count == 1" );
	clk.SyncEntityFlags( 42, eFlags, renderfx, alpha );
	Require( ( eFlags & kEfTachyonTagged ) != 0, "kEfTachyonTagged encoded in eFlags" );
	clk.Tick( 5.1f );
	Require( !clk.IsTachyonTagged( 42 ), "Tachyon tag expires after 5s" );

	// Acoustic trail cadence + regression: large dt wraps cleanly without pulse burst
	Require( clk.StepAcousticTrail( 42, 2.00f, true ), "Large dt emits single wrapped acoustic pulse" );
	Require( !clk.StepAcousticTrail( 42, 0.05f, true ), "No immediate follow-up burst after large dt wrap" );
	Require( !clk.StepAcousticTrail( 42, 1.00f, false ), "Stationary cloaked actor silent" );
}

void TestProgressionAndPersistant()
{
	using namespace hz_sim;
	ProgressionSystem& pr = ProgressionSystem::Get();
	pr.Reset();

	size_t modCount = 0;
	const WeaponModuleDef* mods = ProgressionSystem::GetAllWeaponModules( modCount );
	Require( mods != nullptr && modCount == 8, "Exactly 8 weapon modules defined" );

	size_t perkCount = 0;
	const OfficerPerkDef* perks = ProgressionSystem::GetAllOfficerPerks( perkCount );
	Require( perks != nullptr && perkCount == 12, "Exactly 12 officer perks defined" );

	// Scan deduplication per entity ID
	Require( pr.RecordTricorderScan( 101, ResearchCategory::Tech, 2 ), "First scan of 101 succeeds" );
	Require( !pr.RecordTricorderScan( 101, ResearchCategory::Tech, 2 ), "Duplicate scan of 101 blocked" );
	Require( pr.RecordTricorderScan( 102, ResearchCategory::Bio, 2 ), "First scan of 102 succeeds" );
	Require( pr.RecordTricorderScan( 103, ResearchCategory::Tactical, 2 ), "First scan of 103 succeeds" );
	Require( pr.GetResearchData( ResearchCategory::Tech ) == 2, "Tech == 2" );
	Require( pr.GetResearchData( ResearchCategory::Bio ) == 2, "Bio == 2" );
	Require( pr.GetResearchData( ResearchCategory::Tactical ) == 2, "Tactical == 2" );

	// Purchase & equip weapon module + officer perks across all 3 branches
	Require( !pr.PurchaseModule( MODBIT_CRYO_HEAT_SINK ), "Purchase Cryo Heat Sink fails with 2/3 Tech" );
	pr.RecordTricorderScan( 104, ResearchCategory::Tech, 1 );
	Require( pr.PurchaseModule( MODBIT_CRYO_HEAT_SINK ), "Purchase Cryo Heat Sink (cost 3 Tech)" );
	Require( !pr.EquipModule( MODBIT_CRYO_HEAT_SINK | MODBIT_QUANTUM_WARHEAD, true ), "Composite mask with un-unlocked bits rejected" );
	Require( pr.EquipModule( MODBIT_CRYO_HEAT_SINK, true ), "Equip Cryo Heat Sink" );
	Require( Near( pr.GetThermalCoolRateMultiplier(), 1.20f ), "Equipped Cryo Heat Sink boosts cooling (+20%)" );

	pr.AddResearchData( ResearchCategory::Tech, 5 );
	pr.AddResearchData( ResearchCategory::Bio, 5 );
	pr.AddResearchData( ResearchCategory::Tactical, 5 );

	Require( pr.PurchasePerk( PERKBIT_ADAPTIVE_SHIELDING ), "Purchase Tactics perk" );
	Require( pr.PurchasePerk( PERKBIT_THERMAL_VENTING ), "Purchase Engineering perk" );
	Require( pr.PurchasePerk( PERKBIT_MAGBOOT_EFFICIENCY ), "Purchase MagBoot Efficiency perk" );
	Require( pr.PurchasePerk( PERKBIT_BIO_REGEN ), "Purchase Science BioRegen perk" );
	Require( pr.PurchasePerk( PERKBIT_TACHYON_BOOST ), "Purchase Science TachyonBoost perk" );

	Require( pr.GetIncomingDamageMultiplier() < 1.0f, "Adaptive Shielding lowers incoming dmg" );
	Require( Near( pr.GetThermalCoolRateMultiplier(), 1.45f ), "Cryo + Thermal Venting stacks cooling (+45%)" );
	Require( Near( pr.GetMagBootSpeedMultiplier(), 1.25f ), "MagBoot Efficiency boosts Zero-G speed (+25%)" );
	Require( Near( pr.GetBioRegenRatePerSec(), 1.5f ), "BioRegen rate active (1.5 HP/s)" );
	Require( Near( pr.GetTachyonRangeMultiplier(), 1.50f ), "TachyonBoost boosts range (+50%)" );

	// Persistant binary round-trip
	std::vector<uint8_t> blob;
	Require( pr.SavePersistantBytes( blob ), "SavePersistantBytes succeeds" );

	pr.Reset();
	Require( pr.GetEquippedModulesMask() == 0, "Cleared after Reset" );
	Require( pr.LoadPersistantBytes( blob ), "LoadPersistantBytes restores progression" );
	Require( pr.IsModuleEquipped( MODBIT_CRYO_HEAT_SINK ), "Equipped module restored" );
	Require( pr.HasPerk( PERKBIT_BIO_REGEN ), "Officer perk restored" );
	Require( pr.GetResearchData( ResearchCategory::Tech ) > 0, "Tech research balance restored" );
}

void TestHubAndHolodeck()
{
	using namespace hz_sim;

	// HUB-03 Schedule
	HubScheduleManager& hs = HubScheduleManager::Get();
	hs.Reset();
	hs.SetEpisode( 2 );
	const int loaded = hs.LoadFromScriptText(
		"// comment\n"
		"ep2_munro 2 use_briefing_console alert_station_alpha\n"
		"ep1_crew 1 idle_corridor alert_brace\n" );
	Require( loaded == 2, "Loaded 2 schedule lines from script text" );
	Require( hs.GetActiveEntries().size() == 1, "Only episode 2 entry active" );
	Require( hs.GetEffectiveActionForNpc( "ep2_munro", false ) == "use_briefing_console", "Normal smart object" );
	Require( hs.GetEffectiveActionForNpc( "ep2_munro", true ) == "alert_station_alpha", "Hull breach priority switch" );
	Require( hs.GetEffectiveActionForNpc( "unassigned_ensign", true ) == "alert_cover", "Hull breach fallback action" );
	hs.SetRedAlert( true );
	Require( hs.GetEffectiveActionForNpc( "ep2_munro", false ) == "alert_station_alpha", "RedAlert action switch" );

	// HUB-03 Dialogue + Squad Perk Unlock
	ProgressionSystem::Get().Reset();
	HubDialogueManager& hd = HubDialogueManager::Get();
	hd.Reset();
	HubDialogueNode n;
	n.id = "eng_chell_1";
	n.speaker = "Chell";
	n.prompt = "Ready to tune EPS?";
	n.voiceAsset = "sound/dialog/chell_eps.wav";
	n.lipsyncAsset = "sound/dialog/chell_eps.dfls";
	n.choices.push_back( { "Authorize EPS optimization", "eng_chell_done", SQUADPERK_CHELL_EPS_OPTIMIZE } );
	hd.RegisterNode( n );

	HubDialogueNode n2;
	n2.id = "eng_chell_done";
	n2.speaker = "Chell";
	n2.prompt = "EPS relays calibrated.";
	n2.choices.push_back( { "Dismiss", "", 0u } );
	hd.RegisterNode( n2 );

	Require( hd.StartDialogue( "eng_chell_1" ), "StartDialogue enters node" );
	Require( hd.GetLastVoiceAsset() == "sound/dialog/chell_eps.wav", "Original voice asset tracked" );
	Require( hd.GetLastLipsyncAsset() == "sound/dialog/chell_eps.dfls", "Original lipsync asset tracked" );
	Require( hd.SelectChoice( 0 ), "SelectChoice unlocks squad perk and transitions" );
	Require( ProgressionSystem::Get().HasSquadPerk( SQUADPERK_CHELL_EPS_OPTIMIZE ), "Squad perk unlocked via dialogue" );
	Require( hd.IsActive() && hd.GetCurrentNode()->id == "eng_chell_done", "Transitioned to eng_chell_done" );
	Require( hd.SelectChoice( 0 ), "Leaf choice ends dialogue cleanly" );
	Require( !hd.IsActive(), "Dialogue ends at leaf target" );

	// HOLO-01 Simulation Modes + Links + Malfunction
	HolodeckSimManager& hl = HolodeckSimManager::Get();
	hl.Reset();
	Require( hl.GetMode() == HolodeckMode::Idle, "Starts Idle" );
	Require( hl.CycleMode() == HolodeckMode::CombatTraining, "Cycle 1 -> CombatTraining" );
	Require( hl.IsEnemyHolographicNonLethal(), "CombatTraining enemies non-lethal by default" );
	Require( hl.GetWave() == 1, "Wave starts at 1 in active mode" );
	hl.AdvanceWave();
	Require( hl.GetWave() == 2, "Wave incremented to 2" );

	hl.SetMode( HolodeckMode::ZeroGRange );
	Require( hl.IsZeroGLinkActive(), "ZeroGRange links ZeroGSystem" );
	Require( !hl.IsBorgLabLinkActive(), "BorgLab link off in ZeroGRange" );

	hl.SetMode( HolodeckMode::BorgLab );
	Require( hl.IsBorgLabLinkActive(), "BorgLab links BorgAdaptationManager" );
	hl.SetMalfunction( true );
	Require( !hl.IsEnemyHolographicNonLethal(), "Malfunction disables holodeck safety" );
}

} // namespace

int main()
{
	TestSquadStancesRolesAndScriptedPriority();
	TestHyposprayReviveLoop();
	TestCloakSystem();
	TestProgressionAndPersistant();
	TestHubAndHolodeck();
	std::printf( "squad_cloak_prog_test: OK\n" );
	return 0;
}
