/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_WEAPON_OVERHEAT_H
#define HZ_SIM_WEAPON_OVERHEAT_H

#include <cstdint>
#include <vector>

class Archiver;
class Player;
class Weapon;

namespace hz_sim
{

enum class ThermalPhase : uint8_t
{
	Nominal = 0,
	Overheated = 1,
	VentSuccess = 2,
	VentPenalty = 3,
};

struct WeaponThermalState
{
	float heat = 0.0f;
	ThermalPhase phase = ThermalPhase::Nominal;
	float ventProgress = 0.0f;
	float ventDurationSec = 2.2f;
	float graceTimer = 0.0f;
	float coolWinMin = 0.42f;
	float coolWinMax = 0.66f;
	bool overloadLocked = false;
};

struct ActiveWeaponThermalTelemetry
{
	bool valid = false;
	bool isThermal = false;
	float heat = 0.0f;
	uint8_t phase = 0;
	float ventProgress = 0.0f;
	float coolWinMin = 0.42f;
	float coolWinMax = 0.66f;
	bool inVacuum = false;
	uint8_t phaserMode = 1;
	int freqBand = 0;
};

struct SpecialChargeDropSpec
{
	const char* modelPath = "models/item/ammo_fed_small.tik";
	const char* ammoName = "Fed";
	int amount = 25;
};

// COMB-01: Phaser Overload Toss / Thermal Core Ejection constants & state.
constexpr float kThermalCoreMinHeat = 0.65f;
constexpr float kThermalCoreCooldownSec = 14.0f;
constexpr float kThermalCoreFuseSec = 1.8f;
constexpr float kThermalCoreBlastRadius = 220.0f;
constexpr float kThermalCoreBlastDamage = 135.0f;
constexpr float kThermalCorePanicRadius = 260.0f;
constexpr float kThermalCoreGravity = 800.0f;

struct ActiveThermalCore
{
	int coreId = 0;
	float pos[3]{};
	float vel[3]{};
	float floorZ = 0.0f;
	float fuseSec = kThermalCoreFuseSec;
	float blastRadius = kThermalCoreBlastRadius;
	float blastDamage = kThermalCoreBlastDamage;
	float panicRadius = kThermalCorePanicRadius;
	bool inVacuum = false;
};

struct ThermalCoreEvent
{
	int coreId = 0;
	float origin[3]{};
	float velocity[3]{};
	float fuseSec = kThermalCoreFuseSec;
	float blastRadius = kThermalCoreBlastRadius;
	float blastDamage = kThermalCoreBlastDamage;
	float panicRadius = kThermalCorePanicRadius;
};

struct ThermalCoreDetonation
{
	int coreId = 0;
	float pos[3]{};
	float radius = kThermalCoreBlastRadius;
	float damage = kThermalCoreBlastDamage;
	bool breaksBorgAdaptation = true;
	bool detonatesConsoles = true;
};

struct ThermalCoreTossState
{
	float coreCooldownSec = 0.0f;
	int nextCoreId = 1;
	std::vector<ActiveThermalCore> activeCores;
};

using ThermalCoreHazardCallback = void ( * )( int coreId, const float pos[3], float radius, bool active );

struct ThermalCoreTraceHit
{
	bool hit = false;
	float fraction = 1.0f;
	float endPos[3]{};
	float normal[3]{ 0.0f, 0.0f, 1.0f };
};

using ThermalCoreTraceCallback = void ( * )( const float start[3],
											 const float end[3],
											 float radius,
											 ThermalCoreTraceHit& out );

class WeaponOverheatSystem
{
public:
	static WeaponOverheatSystem& Get();

	void Reset();
	static bool IsOverheatWeapon( const char* weaponName );

	void SetWeaponThermalState( const WeaponThermalState& state );
	void SetWeaponThermalState( float heat, bool overheated );
	const WeaponThermalState& GetWeaponThermalState() const;
	WeaponThermalState& GetWeaponThermalStateMutable();

	void SetHazardCallback( ThermalCoreHazardCallback cb );
	void SetTraceCallback( ThermalCoreTraceCallback cb );

	float GetThermalCoreCooldownSec() const;
	bool CanEjectThermalCore( const char* weaponName ) const;
	bool CanEjectThermalCore( const char* weaponName, const WeaponThermalState& weaponState ) const;
	const std::vector<ActiveThermalCore>& GetActiveThermalCores() const;

	bool TryEjectThermalCore( const char* weaponName,
							  const float origin[3],
							  const float throwDir[3],
							  float throwSpeed,
							  bool inVacuum,
							  ThermalCoreEvent& outEv );

	bool TryEjectThermalCore( const char* weaponName,
							  WeaponThermalState& weaponState,
							  const float origin[3],
							  const float throwDir[3],
							  float throwSpeed,
							  bool inVacuum,
							  ThermalCoreEvent& outEv );

	void TickThermalCores( float dtSec,
						   bool nearCryoOrReplicator,
						   std::vector<ThermalCoreDetonation>& outDetonations );

	void SerializeState( std::vector<uint8_t>& out ) const;
	bool DeserializeState( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

private:
	void NotifyHazard( int coreId, const float pos[3], float radius, bool active ) const;

	WeaponThermalState weaponState_{};
	ThermalCoreTossState tossState_{};
	ThermalCoreHazardCallback hazardCallback_ = nullptr;
	ThermalCoreTraceCallback traceCallback_ = nullptr;
};

bool IsThermalFedWeaponName( const char* classname );
bool IsSpecialChargeWeaponName( const char* classname );
bool IsThermalFedWeapon( const Weapon& weapon );
bool IsSpecialChargeWeapon( const Weapon& weapon );
bool IsPhaserWeaponName( const char* classname );
bool IsThermalLocked( const WeaponThermalState& state );

void UpdateThermalState( WeaponThermalState& state,
						 float dt,
						 bool firing,
						 bool inVacuum,
						 float heatGenMult = 1.0f,
						 float coolWindowMult = 1.0f );

bool TryActiveCool( WeaponThermalState& state );
void AddThermalHeat( WeaponThermalState& state, float amount, bool inVacuum, float heatGenMult = 1.0f );
void TriggerOverloadThermal( WeaponThermalState& state );

SpecialChargeDropSpec SelectSpecialChargeDropSpec( const char* killerWeaponName, const char* ammoType );
bool TryDropSpecialChargeAmmo( const Weapon* killerWeapon, const float origin[3] );

ActiveWeaponThermalTelemetry GetWeaponThermalTelemetry( const Weapon* weapon );
ActiveWeaponThermalTelemetry GetActiveWeaponThermal( const Player* player );

bool SerializeThermalState( const WeaponThermalState& state, std::vector<uint8_t>& out );
bool DeserializeThermalState( WeaponThermalState& state, const uint8_t* data, size_t size );
void ArchiveThermalState( Archiver& arc, WeaponThermalState& state );

} // namespace hz_sim

#endif // HZ_SIM_WEAPON_OVERHEAT_H
