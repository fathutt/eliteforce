/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_COMBAT_HIT_PIPELINE_H
#define HZ_SIM_COMBAT_HIT_PIPELINE_H

#include <array>
#include <cstdint>
#include <string>

namespace hz_sim
{

enum class DamageChannel : uint8_t
{
	Energy = 0,
	Kinetic = 1,
	Thermal = 2,
	Plasma = 3,
	Explosive = 4,
	Stun = 5,
	WideBeam = 6,
	Bypass = 7,
};

enum class SurfaceMaterialKind : uint8_t
{
	Metal = 0,
	Glass = 1,
	ConsoleLcars = 2,
	BorgShield = 3,
	Flesh = 4,
	EnergyField = 5,
	Rock = 6,
	Count = 7,
};

enum class ScorchEffectKind : uint8_t
{
	None = 0,
	ThermalBeamSeam = 1,
	BlastCrater = 2,
	GlassCrack = 3,
	ShieldRipple = 4,
	SkinBurn = 5,
};

struct MaterialResponse
{
	ScorchEffectKind scorch = ScorchEffectKind::None;
	float damageScale = 1.0f;
	float breachDamageMult = 1.0f;
	float zeroGImpulseScale = 1.0f;
	bool borgAdaptable = false;
	bool triggerConsoleCascade = false;
	bool decloakOnHit = true;
	bool spawnDebris = false;
};

struct DamageImpulse
{
	int attackerEntNum = -1;
	int targetEntNum = -1;
	float origin[3]{};
	float dir[3]{};
	float normal[3]{ 0.0f, 0.0f, 1.0f };
	float baseDamage = 0.0f;
	float knockback = 0.0f;
	DamageChannel channel = DamageChannel::Energy;
	SurfaceMaterialKind material = SurfaceMaterialKind::Metal;
	int freqBand = 0;
	int surfaceFlags = 0;
	int meansOfDeath = 0;
	bool targetIsBorg = false;
	bool targetIsCloaked = false;
	bool targetHasMagBoots = false;
	bool inZeroG = false;
	bool holodeckNonLethal = false;
	const char* weaponClass = "";
};

struct HitResolutionResult
{
	float finalDamage = 0.0f;
	float knockbackVec[3]{};
	ScorchEffectKind scorch = ScorchEffectKind::None;
	bool blockedByBorgAdaptation = false;
	bool triggeredBorgAdaptation = false;
	bool triggeredDecloak = false;
	bool triggeredStun = false;
	bool triggeredConsoleCascade = false;
	bool triggeredGlassBreach = false;
	bool spawnDebris = false;
};

// Pillar 4: unified typed combat hit resolution and declarative material response matrix.
class CombatHitPipeline
{
public:
	static CombatHitPipeline& Get();

	void Reset();
	void LoadDefaults();
	bool LoadMaterialTableFromText( const char* text );

	const MaterialResponse& GetResponse( SurfaceMaterialKind mat ) const;
	void SetResponse( SurfaceMaterialKind mat, const MaterialResponse& resp );

	static SurfaceMaterialKind ClassifySurfaceFlags( int surfaceFlags, bool isGlass, bool isLcars, bool isBorg, bool isFlesh );
	static DamageChannel ClassifyDamageChannel( int meansOfDeath, bool isStun, bool isWideBeam, bool isKinetic );

	HitResolutionResult Resolve( const DamageImpulse& impulse, int currentTimeMs = 0 );

private:
	CombatHitPipeline();
	std::array<MaterialResponse, static_cast<size_t>( SurfaceMaterialKind::Count )> table_{};
	int lastConsoleCascadeMs_ = -10000;
};

} // namespace hz_sim

#endif // HZ_SIM_COMBAT_HIT_PIPELINE_H
