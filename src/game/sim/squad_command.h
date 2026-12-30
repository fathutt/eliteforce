/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_SQUAD_COMMAND_H
#define HZ_SIM_SQUAD_COMMAND_H

#include <cstdint>

class Archiver;

namespace hz_sim
{

enum class SquadStance : uint8_t
{
	FormUp = 0,
	SearchAndDestroy = 1,
	Secure = 2,
	Recall = 3,
};

enum class SquadContextKind : uint8_t
{
	None = 0,
	ReviveAlly = 1,
	HackRepairConsole = 2,
	SealBreach = 3,
	EngageTarget = 4,
	HoldPosition = 5,
	BreachDoor = 6,
	PlaceEnhancer = 7,
};

enum class SquadRole : uint8_t
{
	Engineering = 0,
	MedicalScience = 1,
	Assault = 2,
};

enum class SquadComboAbility : int
{
	ChellEpsOverload = 1,
	JurotTachyonWave = 2,
	KorbanSuppressFire = 3,
};

enum SquadMemberStatus : int
{
	SQUAD_STATUS_READY = 0,
	SQUAD_STATUS_INJURED = 1,
	SQUAD_STATUS_DOWNED = 2,
	SQUAD_STATUS_DEAD = 3,
	SQUAD_STATUS_SCRIPTED = 4,
	SQUAD_STATUS_REVIVING = 5,
};

constexpr int kMaxSquadMembers = 3;
constexpr int kMaxPlayerDownsBeforeGameOver = 2;
constexpr float kDefaultBleedoutSec = 25.0f;
constexpr float kHyposprayReviveSec = 2.0f;
constexpr int kRevivePlayerHealth = 45;
constexpr int kRevivePlayerShields = 25;

struct SquadMemberTelemetry
{
	char name[16]{};
	SquadRole role = SquadRole::Assault;
	int healthPct = 100;
	int shieldPct = 100;
	int status = SQUAD_STATUS_READY;
};

struct SquadMemberRuntime
{
	int entNum = -1;
	bool active = false;
	bool boundToLiveActor = false;
	bool downed = false;
	bool dead = false;
	bool scripted = false;
	bool hasDeferredOrder = false;
	SquadStance deferredStance = SquadStance::FormUp;
	SquadContextKind deferredContext = SquadContextKind::None;
	float deferredPos[3]{};
	int deferredTargetEntNum = -1;
	SquadStance activeStance = SquadStance::FormUp;
	SquadContextKind activeContext = SquadContextKind::None;
	float orderPos[3]{};
	int orderTargetEntNum = -1;
};

struct PlayerDownedState
{
	bool downed = false;
	bool bleedoutFailed = false;
	float bleedoutSec = 0.0f;
	float maxBleedoutSec = kDefaultBleedoutSec;
	int downedCount = 0;
	int reviverSlot = -1;
	float reviveProgressSec = 0.0f;
};

class SquadCommandManager
{
public:
	static SquadCommandManager& Get();

	static SquadRole InferRoleFromName( const char* nameOrArchetype );

	void Reset();
	void SetStance( SquadStance stance );
	SquadStance GetStance() const;
	void SetContextTarget( SquadContextKind kind, const float worldPos[3], int targetEntNum );
	bool HasPriorityContextTarget() const;
	SquadContextKind GetContextKind() const;
	void GetContextTargetPos( float outPos[3] ) const;
	int GetContextTargetEntNum() const;
	void ClearContextTarget();
	bool ExecuteContextAction();
	int GetLastDispatchedSlot() const;

	void SetMemberTelemetry( int slot, const SquadMemberTelemetry& info );
	void GetTelemetry( SquadMemberTelemetry out[kMaxSquadMembers] ) const;

	void AssignRosterMember( int slot, int entNum, const char* nameOrArchetype );
	void ClearRosterMember( int slot );
	int FindSlotByEntNum( int entNum ) const;
	const SquadMemberRuntime* GetMemberRuntime( int slot ) const;

	void SetMemberScripted( int slot, bool scripted );
	bool IsMemberScripted( int slot ) const;
	bool HasDeferredOrder( int slot ) const;
	bool FlushDeferredOrder( int slot );

	void SetMemberDowned( int slot, bool downed );
	bool IsMemberDowned( int slot ) const;
	void SetMemberDead( int slot, bool dead );

	int SelectSpecialistSlot( SquadContextKind kind ) const;
	int SelectReviverSlot() const;

	bool CanEnterPlayerDowned() const;
	bool EnterPlayerDowned();
	bool IsPlayerDowned() const;
	int GetPlayerDownedCount() const;
	float GetPlayerBleedoutSec() const;
	int GetPlayerBleedoutPct() const;
	int GetReviverSlot() const;
	int GetReviverEntNum() const;
	bool TickDownedAndRevive( float dt, bool reviverInRange );
	float GetEffectiveReviveSec() const;
	float GetSquadDamageMultiplier( int slot ) const;
	bool DidPlayerBleedOut() const;
	void ClearPlayerDownedState();

	// TACT-01: Mass Effect-style squad tech combo abilities (Chell / Jurot / Korban).
	static constexpr float kChellComboCooldownSec = 14.0f;
	static constexpr float kJurotComboCooldownSec = 16.0f;
	static constexpr float kKorbanComboCooldownSec = 12.0f;
	static constexpr float kDefaultComboPrimerDurationSec = 7.0f;
	bool OrderSquadComboAbility( SquadComboAbility ability, int targetEntNum, const float targetPos[3], float nowSec );
	float GetComboCooldownRemaining( SquadComboAbility ability, float nowSec ) const;

	void Tick( float dt );
	void Archive( Archiver& arc );

private:
	void UpdateMemberStatusFlag( int slot );
	bool IsSlotAvailable( int slot ) const;

	SquadStance stance_ = SquadStance::FormUp;
	SquadContextKind contextKind_ = SquadContextKind::None;
	float contextPos_[3]{};
	int contextEntNum_ = -1;
	int lastDispatchedSlot_ = -1;
	SquadMemberTelemetry members_[kMaxSquadMembers]{};
	SquadMemberRuntime runtime_[kMaxSquadMembers]{};
	PlayerDownedState downed_{};
	float comboReadyAtSec_[kMaxSquadMembers]{ -1e9f, -1e9f, -1e9f };
	float rebindAccumSec_ = 0.0f;
};

} // namespace hz_sim

#endif // HZ_SIM_SQUAD_COMMAND_H
