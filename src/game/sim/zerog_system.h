/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_ZEROG_SYSTEM_H
#define HZ_SIM_ZEROG_SYSTEM_H

#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

enum class ZeroGMode : uint8_t
{
	Gravity = 0,
	MagLock = 1,
	Eva = 2,
	EvaFreeFloat = Eva,
};

struct BreachHazardSphere
{
	int id = 0;
	float origin[3]{};
	float radius = 0.0f;
	bool active = false;
};

struct ZeroGZoneBox
{
	int zoneId = 0;
	float mins[3]{};
	float maxs[3]{};
	bool hasBounds = false;
	bool gravityEnabled = false;
	bool inVacuum = true;
	bool active = true;
};

struct GravityGeneratorState
{
	int id = 0;
	int zoneId = 0;
	float origin[3]{};
	float health = 100.0f;
	float maxHealth = 100.0f;
	bool enabled = true;
	bool damaged = false;
};

struct PlayerZeroGState
{
	ZeroGMode mode = ZeroGMode::Gravity;
	bool magLocked = false;
	bool magLockPreferred = true;
	float o2Pct = 100.0f;
	bool inVacuum = false;
	bool inZeroG = false;
	bool helmetSealed = false;
	float magLeapCooldown = 0.0f;
	bool magLeaping = false;
	float o2DamageAccum = 0.0f;
	float magNormal[3] = { 0.0f, 0.0f, 1.0f };
	float magLeapTargetNormal[3] = { 0.0f, 0.0f, 1.0f };
	bool hasMagLeapTargetNormal = false;
};

// MOV-01: Tactical movement (slide, kinetic bash, shield discharge, EVA thruster dash).
struct TacticalMoveState
{
	bool sliding = false;
	float slideRemainingSec = 0.0f;
	float slideCooldownSec = 0.0f;
	float slideSpeed = 0.0f;
	float slideDir[3] = { 1.0f, 0.0f, 0.0f };
	float slideFrac = 0.0f;
	float slideRollSign = 1.0f;
	float hullHeight = 96.0f;

	float lastKineticBashSec = -10.0f;
	float lastShieldDischargeSec = -10.0f;
	float lastEvaDashSec = -10.0f;
};

struct KineticBashResult
{
	bool triggered = false;
	bool kinetic = true;
	float range = 84.0f;
	float damage = 45.0f;
	float knockbackSpeed = 340.0f;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float dir[3] = { 1.0f, 0.0f, 0.0f };
	float impulseVel[3] = { 0.0f, 0.0f, 0.0f };
};

struct ShieldDischargeResult
{
	bool triggered = false;
	float armorConsumed = 0.0f;
	float radius = 0.0f;
	float knockbackSpeed = 0.0f;
	float damage = 0.0f;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float evaRecoilVel[3] = { 0.0f, 0.0f, 0.0f };
};

class ZeroGSystem
{
public:
	static constexpr float kMagLockMaxSurfaceDist = 48.0f;
	static constexpr float kMagLeapMaxRange = 768.0f;
	static constexpr float kMagLeapBaseSpeed = 850.0f;
	static constexpr float kDefaultPullStrength = 650.0f;
	static constexpr float kZeroGHullHalfExtent = 18.0f;
	static constexpr int kCrisisGravityZoneBase = 8000;

	// MOV-01: Tactical slide, kinetic bash, shield discharge, and EVA thruster constants.
	static constexpr float kSlideMinTriggerSpeed = 170.0f;
	static constexpr float kSlideDurationSec = 0.62f;
	static constexpr float kSlideCooldownSec = 0.90f;
	static constexpr float kSlideMinSpeed = 340.0f;
	static constexpr float kSlideMaxSpeed = 460.0f;
	static constexpr float kSlideSpeedMult = 1.38f;
	static constexpr float kSlideFrictionDecay = 1.35f;
	static constexpr float kSlideJumpBoostSpeed = 40.0f;
	static constexpr float kSlideHullHeight = 49.0f;
	static constexpr float kSlideMaxRollDeg = 5.5f;

	static constexpr float kKineticBashCooldownSec = 0.45f;
	static constexpr float kKineticBashRange = 84.0f;
	static constexpr float kKineticBashDamage = 45.0f;
	static constexpr float kKineticBashKnockback = 340.0f;

	static constexpr float kShieldDischargeMinArmor = 20.0f;
	static constexpr float kShieldDischargeMaxArmor = 100.0f;
	static constexpr float kShieldDischargeCooldownSec = 2.5f;

	static constexpr float kEvaDashCooldownSec = 1.6f;
	static constexpr float kEvaDashSpeed = 265.0f;

	// ZEROG-02: arbitrary-normal wall/ceiling mag-boot math helpers.
	static void NormalizeOrUp( const float in[3], float out[3] );
	static void BuildUpAlignmentQuat( const float magNormal[3], float outQuat[4] );
	static void RotateVecByQuat( const float q[4], const float v[3], float out[3] );
	static void ComputeMagBasis( const float magNormal[3],
								 const float viewAnglesDeg[3],
								 float outFwd[3],
								 float outLeft[3],
								 float outUp[3] );
	static void ComputeMagEyePos( const float origin[3],
								  const float magNormal[3],
								  float viewheight,
								  float outEye[3] );
	static void ProjectWishOntoPlane( const float wishVel[3],
									  const float planeNormal[3],
									  float outVel[3] );

	static ZeroGSystem& Get();

	void Reset();
	void RegisterZone( int zoneId, const float mins[3], const float maxs[3], bool gravityEnabled, bool inVacuum, bool active = true );
	void TriggerTemporaryGravityFailure( int sectorId, const float mins[3], const float maxs[3], float durationSec );
	void Tick( float dt );
	void SetZoneActive( int zoneId, bool active );
	void SetZoneGravity( int zoneId, bool enabled );
	void SetZoneVacuum( int zoneId, bool inVacuum );
	bool IsZoneZeroG( int zoneId ) const;
	bool IsZoneVacuum( int zoneId ) const;
	bool IsPointInZeroG( const float origin[3] ) const;
	bool IsPointInVacuum( const float origin[3] ) const;

	void RegisterGravityGenerator( int id, const float origin[3], int zoneId = 0, bool enabled = true, float maxHealth = 100.0f );
	void SetGravityGeneratorEnabled( int id, bool enabled );
	bool DamageGravityGenerator( int id, float damage );
	bool RepairGravityGenerator( int id, float amount );
	const GravityGeneratorState* GetGravityGenerator( int id ) const;

	void UpdatePlayerO2( float& o2Pct, bool inVacuum, float dt ) const;
	void RegisterBreachHazard( int id, const float origin[3], float radius, bool active );
	void GetActiveBreachHazards( std::vector<BreachHazardSphere>& out ) const;
	bool ComputeBreachPull( const float pos[3], float outVel[3] ) const;

	void ToggleMagLock();
	void SetMagLockPreferred( bool preferred );
	bool IsMagLockPreferred() const;
	void SetPlayerHelmetSealed( bool sealed );
	const PlayerZeroGState& GetPlayerState() const;
	PlayerZeroGState& GetPlayerStateMutable();

	bool ComputeMagLeapVelocity( const float start[3], const float target[3], bool gyroEquipped, float outVel[3] ) const;
	bool ShouldEntityFloat( const float pos[3], bool hasMagBoots ) const;
	bool ShouldSuppressFireOrSmokeAt( const float pos[3] ) const;
	bool TryFieldRepairAt( const float origin[3], float amount, float maxRadius = 128.0f );

	// MOV-01: Tactical Slide, Kinetic Melee Bash, Shield Discharge, EVA Dash & Newtonian Recoil.
	bool IsSliding() const;
	float GetSlideFrac() const;
	float GetSlideRollDeg() const;
	const TacticalMoveState& GetTacticalMoveState() const;
	bool StepSlide( bool groundedOrMagLocked,
					bool wantsCrouch,
					bool wantsJump,
					const float surfaceNormal[3],
					float ioVelocity[3],
					float dtSec,
					float* outHullHeight = nullptr,
					bool* outJumpCancelled = nullptr );

	bool TryKineticBash( const float eyePos[3],
						 const float aimDir[3],
						 float nowSec,
						 KineticBashResult& out );

	bool TryShieldDischarge( const float playerPos[3],
							 const float aimDir[3],
							 float& armorAmount,
							 bool inOpenEva,
							 float nowSec,
							 ShieldDischargeResult& out );

	bool TryEvaDash( const float wishDir[3],
					 float outVelocityDelta[3],
					 float nowSec,
					 const float fallbackForward[3] = nullptr );

	float ComputeEvaWeaponRecoil( const char* weaponName,
								  const float aimDir[3],
								  float outVelocityDelta[3] ) const;

	bool ApplyEvaWeaponRecoil( const char* weaponName,
							   const float aimDir[3],
							   float ioVelocity[3] ) const;

	void SerializeState( std::vector<uint8_t>& out ) const;
	bool DeserializeState( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

private:
	ZeroGZoneBox* FindZone( int zoneId );
	const ZeroGZoneBox* FindZone( int zoneId ) const;
	void SyncGeneratorToZone( const GravityGeneratorState& gen );

	struct TempGravityOutage
	{
		int zoneId = 0;
		int sectorId = 0;
		float remainingSec = 0.0f;
	};

	bool globalZeroG_ = false;
	bool globalVacuum_ = false;
	std::vector<ZeroGZoneBox> zones_;
	std::vector<GravityGeneratorState> generators_;
	std::vector<BreachHazardSphere> hazards_;
	std::vector<TempGravityOutage> tempOutages_;
	PlayerZeroGState playerState_;
	TacticalMoveState tacticalMove_;
};

} // namespace hz_sim

#endif // HZ_SIM_ZEROG_SYSTEM_H
