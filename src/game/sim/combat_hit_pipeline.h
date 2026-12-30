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
#include <vector>

class Archiver;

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

// Matches DF3/DFW forcefield surface bit without game -> asset header coupling.
constexpr uint32_t kSurfForceField = 0x00010000u;
constexpr int kMaxBeamRicochetBounces = 2;
constexpr float kBeamRicochetDamageRetention = 0.85f;
constexpr float kBeamRicochetNormalOffset = 1.5f;
constexpr float kBeamRicochetMaxAbsDot = 0.88f;
constexpr float kBeamRicochetMinAbsDot = 0.05f;

struct BeamRicochetSegment
{
	float start[3]{};
	float end[3]{};
	float dir[3]{};
	float damage = 0.0f;
	int bounceIndex = 0;
};

struct BeamRicochetResult
{
	bool reflected = false;
	float nextOrigin[3]{};
	float nextDir[3]{};
	float nextDamage = 0.0f;
	int nextBounceIndex = 0;
	BeamRicochetSegment incomingSegment{};
};

enum class EnemyWeakModule : int
{
	None = 0,
	BorgShieldNode = 1,
	RomulanCloakGenerator = 2,
	TurretOpticalSensor = 3,
};

enum class ComboPrimerKind : int
{
	None = 0,
	EpsOverload = 1,
	TachyonExpose = 2,
	SuppressPin = 3,
};

struct ComboDetonationResult
{
	bool detonated = false;
	ComboPrimerKind primer = ComboPrimerKind::None;
	float bonusDamage = 0.0f;
	float blastRadius = 0.0f;
	bool breaksBorgAdaptation = false;
	bool stripsCloak = false;
	float shieldDamageMult = 1.0f;
};

struct ComboPrimerEntry
{
	int entityNum = -1;
	ComboPrimerKind primer = ComboPrimerKind::None;
	float expireTimeSec = 0.0f;
};

// Shared inline primer storage so SquadCommandManager can prime targets without
// forcing standalone squad tests to link combat_hit_pipeline.cpp.
namespace detail
{
inline std::vector<ComboPrimerEntry>& SharedComboPrimers()
{
	static std::vector<ComboPrimerEntry> entries;
	return entries;
}

inline void PrimeComboTargetShared( int entityNum, ComboPrimerKind primer, float durationSec, float nowSec )
{
	if ( entityNum < 0 || primer == ComboPrimerKind::None || !( durationSec > 0.0f ) )
	{
		return;
	}
	auto& entries = SharedComboPrimers();
	const float expire = nowSec + durationSec;
	for ( ComboPrimerEntry& e : entries )
	{
		if ( e.entityNum == entityNum )
		{
			e.primer = primer;
			e.expireTimeSec = expire;
			return;
		}
	}
	entries.push_back( ComboPrimerEntry{ entityNum, primer, expire } );
}
} // namespace detail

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
	const char* targetClassOrModel = "";
	float hitRelHeight01 = -1.0f;
	bool frontHit = true;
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
	EnemyWeakModule weakModule = EnemyWeakModule::None;
	float weakModuleDamageMult = 1.0f;
	ComboDetonationResult comboDetonation{};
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
	static bool EvaluateBeamRicochet( const float start[3],
									  const float dir[3],
									  const float hitPos[3],
									  const float hitNormal[3],
									  uint32_t surfaceFlags,
									  const char* materialName,
									  int bounceIndex,
									  float baseDamage,
									  BeamRicochetResult& out );
	static bool EvaluateEnemyWeakModule( const char* enemyClassOrModel,
										 float hitRelHeight01,
										 bool frontHit,
										 EnemyWeakModule& outModule,
										 float& outBonusDamageMult );

	// TACT-01: Mass Effect-style squad tech combo primers & detonations.
	void PrimeTargetForCombo( int entityNum, ComboPrimerKind primer, float durationSec = 7.0f, float nowSec = 0.0f );
	ComboPrimerKind GetActivePrimer( int entityNum, float nowSec ) const;
	bool TryDetonateCombo( int entityNum, DamageChannel triggerChannel, float nowSec, ComboDetonationResult& out );
	float GetSuppressionFireRateMult( int entityNum, float nowSec ) const;
	void TickComboPrimers( float nowSec );
	void ClearComboPrimers();
	void SerializeComboPrimers( std::vector<uint8_t>& out ) const;
	bool DeserializeComboPrimers( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

	HitResolutionResult Resolve( const DamageImpulse& impulse, int currentTimeMs = 0 );

private:
	CombatHitPipeline();
	std::array<MaterialResponse, static_cast<size_t>( SurfaceMaterialKind::Count )> table_{};
	int lastConsoleCascadeMs_ = -10000;
	bool inComboSplash_ = false;
};

} // namespace hz_sim

#endif // HZ_SIM_COMBAT_HIT_PIPELINE_H
