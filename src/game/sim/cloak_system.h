/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_CLOAK_SYSTEM_H
#define HZ_SIM_CLOAK_SYSTEM_H

#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

// EntityState::eFlags bits consumed by cgame M4 (RF_DISTORTION + DF3_OVERLAY_CLOAK) and UI-04.
constexpr int kEfCloakActive   = ( 1 << 16 );
constexpr int kEfCloakFlicker  = ( 1 << 17 );
constexpr int kEfTachyonTagged = ( 1 << 18 );

// Zero-G / Mag-boot / Squad-downed eFlags bits on EntityState::eFlags.
constexpr int kEfMagBootsActive    = ( 1 << 19 );
constexpr int kEfSuitShieldActive  = ( 1 << 20 );
constexpr int kEfActorDowned       = ( 1 << 21 );

enum class CloakState : uint8_t
{
	Revealed = 0,
	Flickering = 1,
	Cloaked = 2,
};

struct CloakActorState
{
	int entNum = -1;
	CloakState state = CloakState::Revealed;
	float revealTimer = 0.0f;
	float tachyonTimer = 0.0f;
	float acousticTimer = 0.0f;
	bool tachyonTagged = false;
	bool baseCloakCapable = false;
	bool cloakDestroyed = false;
};

class CloakSystemManager
{
public:
	static CloakSystemManager& Get();

	void Reset();
	void SetCloaked( int entNum, bool cloaked );
	void TriggerFlicker( int entNum, float durationSec = 2.5f );
	void TriggerWideBeamDecloak( int entNum, float durationSec = 4.0f );
	void DisableCloakPermanently( int entityNum );
	bool IsCloakDestroyed( int entityNum ) const;
	void SetTachyonTagged( int entNum, bool tagged );
	void TriggerTachyonTag( int entNum, float durationSec = 8.0f );
	CloakState GetState( int entNum ) const;
	bool IsTachyonTagged( int entNum ) const;
	bool IsCloakCapable( int entNum ) const;
	int GetTachyonTaggedCount() const;
	bool StepAcousticTrail( int entNum, float dt, bool isMoving );
	void SyncEntityFlags( int entNum, int& eFlags, int& renderfx, float& alpha ) const;
	void RemoveActor( int entNum );
	void Tick( float dt );
	void Archive( Archiver& arc );

private:
	CloakActorState& FindOrCreate( int entNum );
	const CloakActorState* FindConst( int entNum ) const;
	std::vector<CloakActorState> actors_;
};

} // namespace hz_sim

#endif // HZ_SIM_CLOAK_SYSTEM_H
