/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_PROGRESSION_SYSTEM_H
#define HZ_SIM_PROGRESSION_SYSTEM_H

#include <cstddef>
#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

enum class ResearchCategory : uint8_t
{
	Tech = 0,
	Bio = 1,
	Tactical = 2,
};

enum WeaponModuleBit : uint32_t
{
	MODBIT_AUTO_REMODULATOR   = 1u << 0,
	MODBIT_CUTTING_CRYSTAL    = 1u << 1,
	MODBIT_WIDE_PHASER_LENS   = 1u << 2,
	MODBIT_CASCADE_RESONATOR  = 1u << 3,
	MODBIT_PIERCING_IMOD      = 1u << 4,
	MODBIT_ZEROG_GYRO         = 1u << 5,
	MODBIT_QUANTUM_WARHEAD    = 1u << 6,
	MODBIT_CRYO_HEAT_SINK     = 1u << 7,
};

constexpr uint32_t kAllWeaponModulesMask = 0xFFu;

enum class PerkBranch : uint8_t
{
	Tactics = 0,
	Engineering = 1,
	Science = 2,
};

enum OfficerPerkBit : uint32_t
{
	// Tactics branch (4 perks)
	PERKBIT_COMBAT_REFLEX       = 1u << 0,
	PERKBIT_ADAPTIVE_SHIELDING  = 1u << 1,
	PERKBIT_SUPPRESSIVE_FIRE    = 1u << 2,
	PERKBIT_TACTICAL_RELOAD     = 1u << 3,

	// Engineering branch (4 perks)
	PERKBIT_THERMAL_VENTING     = 1u << 4,
	PERKBIT_MAGBOOT_EFFICIENCY  = 1u << 5,
	PERKBIT_EPS_OVERCLOCK       = 1u << 6,
	PERKBIT_REINFORCED_ARMOR    = 1u << 7,

	// Science branch (4 perks)
	PERKBIT_TACHYON_BOOST       = 1u << 8,
	PERKBIT_BIO_REGEN           = 1u << 9,
	PERKBIT_DEEP_SCAN           = 1u << 10,
	PERKBIT_STASIS_AMPLIFIER    = 1u << 11,
};

constexpr uint32_t kAllOfficerPerksMask = 0xFFFu;

enum SquadPerkBit : uint32_t
{
	SQUADPERK_CHELL_EPS_OPTIMIZE = 1u << 0,
	SQUADPERK_JUROT_HYPO_FAST    = 1u << 1,
	SQUADPERK_KORBAN_BREACH      = 1u << 2,
	SQUADPERK_TELSIA_OVERWATCH   = 1u << 3,
};

struct WeaponModuleDef
{
	uint32_t bit = 0;
	const char* id = "";
	const char* name = "";
	ResearchCategory category = ResearchCategory::Tech;
	int cost = 1;
};

struct OfficerPerkDef
{
	uint32_t bit = 0;
	PerkBranch branch = PerkBranch::Tactics;
	const char* id = "";
	const char* name = "";
	ResearchCategory category = ResearchCategory::Tactical;
	int cost = 1;
};

class ProgressionSystem
{
public:
	static constexpr uint64_t kInvalidScanKey = ~0ULL;

	static ProgressionSystem& Get();

	static const WeaponModuleDef* GetAllWeaponModules( size_t& outCount );
	static const OfficerPerkDef* GetAllOfficerPerks( size_t& outCount );
	static uint64_t MakeEntityScanKey( int entNum, int spawnTimeMs );

	void Reset();
	void ResetScannedEntities();

	void AddResearchData( ResearchCategory cat, int amount );
	int GetResearchData( ResearchCategory cat ) const;
	bool RecordTricorderScan( int entityId, ResearchCategory cat, int amount = 1 );
	bool RecordTricorderScanKey( uint64_t entityKey, ResearchCategory cat, int amount = 1 );
	bool HasScannedEntity( int entityId ) const;
	bool HasScannedEntityKey( uint64_t entityKey ) const;
	int GetScannedEntityCount() const;

	void UnlockModule( uint32_t moduleBit );
	bool PurchaseModule( uint32_t moduleBit );
	bool EquipModule( uint32_t moduleBit, bool equip );
	bool IsModuleUnlocked( uint32_t moduleBit ) const;
	bool IsModuleEquipped( uint32_t moduleBit ) const;

	void UnlockPerk( uint32_t perkBit );
	bool PurchasePerk( uint32_t perkBit );
	bool HasPerk( uint32_t perkBit ) const;

	void UnlockSquadPerk( uint32_t squadBit );
	bool HasSquadPerk( uint32_t squadBit ) const;

	uint32_t GetUnlockedModulesMask() const;
	uint32_t GetEquippedModulesMask() const;
	uint32_t GetPerksMask() const;
	uint32_t GetSquadPerksMask() const;

	// Gameplay effect multipliers driven by equipped modules and unlocked perks.
	float GetThermalCoolRateMultiplier() const;
	float GetMagBootSpeedMultiplier() const;
	float GetTachyonRangeMultiplier() const;
	float GetIncomingDamageMultiplier() const;
	float GetBioRegenRatePerSec() const;
	float GetDamageOutputMultiplier() const;
	float GetStasisDurationMultiplier() const;

	bool SavePersistantBytes( std::vector<uint8_t>& out ) const;
	bool LoadPersistantBytes( const std::vector<uint8_t>& in );

	void Archive( Archiver& arc );
	void ArchivePersistant( Archiver& arc );

private:
	int techData_ = 0;
	int bioData_ = 0;
	int tactData_ = 0;
	uint32_t unlockedModulesMask_ = 0;
	uint32_t equippedModulesMask_ = 0;
	uint32_t perksMask_ = 0;
	uint32_t squadPerksMask_ = 0;
	std::vector<uint64_t> scannedEntityKeys_;
};

} // namespace hz_sim

#endif // HZ_SIM_PROGRESSION_SYSTEM_H
