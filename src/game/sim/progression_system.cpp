/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#endif

#include "progression_system.h"

#include <algorithm>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "archive.h"
#endif

namespace hz_sim
{

namespace
{

constexpr uint32_t kProgBlobMagic = 0x50524F47u; // "PROG"
constexpr uint32_t kProgBlobVersion = 2u;

const WeaponModuleDef kWeaponModules[] = {
	{ MODBIT_AUTO_REMODULATOR,  "auto_remodulator",  "Auto-Remodulator",   ResearchCategory::Tech,     3 },
	{ MODBIT_CUTTING_CRYSTAL,   "cutting_crystal",   "Cutting Crystal",    ResearchCategory::Tech,     3 },
	{ MODBIT_WIDE_PHASER_LENS,  "wide_phaser_lens",  "Wide-Phaser Lens",   ResearchCategory::Tech,     2 },
	{ MODBIT_CASCADE_RESONATOR, "cascade_resonator", "Cascade Resonator",  ResearchCategory::Tactical, 4 },
	{ MODBIT_PIERCING_IMOD,     "piercing_imod",     "Piercing I-Mod",     ResearchCategory::Tactical, 4 },
	{ MODBIT_ZEROG_GYRO,        "zerog_gyro",        "Zero-G Stabilizer",  ResearchCategory::Tech,     2 },
	{ MODBIT_QUANTUM_WARHEAD,   "quantum_warhead",   "Quantum Warhead",    ResearchCategory::Tactical, 5 },
	{ MODBIT_CRYO_HEAT_SINK,    "cryo_heat_sink",    "Cryo Heat Sink",     ResearchCategory::Tech,     3 },
};

const OfficerPerkDef kOfficerPerks[] = {
	// Tactics
	{ PERKBIT_COMBAT_REFLEX,      PerkBranch::Tactics,     "combat_reflex",      "Combat Reflex",       ResearchCategory::Tactical, 2 },
	{ PERKBIT_ADAPTIVE_SHIELDING, PerkBranch::Tactics,     "adaptive_shielding", "Adaptive Shielding",  ResearchCategory::Tactical, 3 },
	{ PERKBIT_SUPPRESSIVE_FIRE,   PerkBranch::Tactics,     "suppressive_fire",   "Suppressive Fire",    ResearchCategory::Tactical, 3 },
	{ PERKBIT_TACTICAL_RELOAD,    PerkBranch::Tactics,     "tactical_reload",    "Tactical Reload",     ResearchCategory::Tactical, 4 },
	// Engineering
	{ PERKBIT_THERMAL_VENTING,    PerkBranch::Engineering, "thermal_venting",    "Thermal Venting",     ResearchCategory::Tech,     2 },
	{ PERKBIT_MAGBOOT_EFFICIENCY, PerkBranch::Engineering, "magboot_efficiency", "Mag-Boot Efficiency", ResearchCategory::Tech,     2 },
	{ PERKBIT_EPS_OVERCLOCK,      PerkBranch::Engineering, "eps_overclock",      "EPS Overclock",       ResearchCategory::Tech,     3 },
	{ PERKBIT_REINFORCED_ARMOR,   PerkBranch::Engineering, "reinforced_armor",   "Reinforced Armor",    ResearchCategory::Tech,     4 },
	// Science
	{ PERKBIT_TACHYON_BOOST,      PerkBranch::Science,     "tachyon_boost",      "Tachyon Boost",       ResearchCategory::Bio,      2 },
	{ PERKBIT_BIO_REGEN,          PerkBranch::Science,     "bio_regen",          "Bio-Regeneration",    ResearchCategory::Bio,      3 },
	{ PERKBIT_DEEP_SCAN,          PerkBranch::Science,     "deep_scan",          "Deep Tricorder Scan", ResearchCategory::Bio,      2 },
	{ PERKBIT_STASIS_AMPLIFIER,   PerkBranch::Science,     "stasis_amplifier",   "Stasis Amplifier",    ResearchCategory::Bio,      4 },
};

void AppendU32( std::vector<uint8_t>& out, uint32_t v )
{
	const size_t pos = out.size();
	out.resize( pos + sizeof( v ) );
	std::memcpy( out.data() + pos, &v, sizeof( v ) );
}

bool ReadU32( const std::vector<uint8_t>& in, size_t& cursor, uint32_t& out )
{
	if ( cursor + sizeof( out ) > in.size() )
	{
		return false;
	}
	std::memcpy( &out, in.data() + cursor, sizeof( out ) );
	cursor += sizeof( out );
	return true;
}

} // namespace

ProgressionSystem& ProgressionSystem::Get()
{
	static ProgressionSystem instance;
	return instance;
}

const WeaponModuleDef* ProgressionSystem::GetAllWeaponModules( size_t& outCount )
{
	outCount = sizeof( kWeaponModules ) / sizeof( kWeaponModules[0] );
	return kWeaponModules;
}

const OfficerPerkDef* ProgressionSystem::GetAllOfficerPerks( size_t& outCount )
{
	outCount = sizeof( kOfficerPerks ) / sizeof( kOfficerPerks[0] );
	return kOfficerPerks;
}

void ProgressionSystem::Reset()
{
	techData_ = 0;
	bioData_ = 0;
	tactData_ = 0;
	unlockedModulesMask_ = 0;
	equippedModulesMask_ = 0;
	perksMask_ = 0;
	squadPerksMask_ = 0;
	scannedEntityKeys_.clear();
}

void ProgressionSystem::ResetScannedEntities()
{
	scannedEntityKeys_.clear();
}

uint64_t ProgressionSystem::MakeEntityScanKey( int entNum, int spawnTimeMs )
{
	if ( entNum < 0 )
	{
		return kInvalidScanKey;
	}
	const uint64_t lo = static_cast<uint64_t>( static_cast<uint32_t>( entNum ) );
	const uint64_t hi = static_cast<uint64_t>( static_cast<uint32_t>( std::max( 0, spawnTimeMs ) ) );
	return ( hi << 32 ) | lo;
}

void ProgressionSystem::AddResearchData( ResearchCategory cat, int amount )
{
	if ( amount <= 0 )
	{
		return;
	}
	switch ( cat )
	{
	case ResearchCategory::Tech:     techData_ += amount; break;
	case ResearchCategory::Bio:      bioData_ += amount; break;
	case ResearchCategory::Tactical: tactData_ += amount; break;
	}
}

int ProgressionSystem::GetResearchData( ResearchCategory cat ) const
{
	switch ( cat )
	{
	case ResearchCategory::Tech:     return techData_;
	case ResearchCategory::Bio:      return bioData_;
	case ResearchCategory::Tactical: return tactData_;
	default:                         return 0;
	}
}

bool ProgressionSystem::RecordTricorderScanKey( uint64_t entityKey, ResearchCategory cat, int amount )
{
	if ( entityKey == kInvalidScanKey || amount <= 0 )
	{
		return false;
	}
	if ( HasScannedEntityKey( entityKey ) )
	{
		return false;
	}
	auto it = std::lower_bound( scannedEntityKeys_.begin(), scannedEntityKeys_.end(), entityKey );
	scannedEntityKeys_.insert( it, entityKey );

	const int bonus = HasPerk( PERKBIT_DEEP_SCAN ) ? 1 : 0;
	AddResearchData( cat, amount + bonus );
	return true;
}

bool ProgressionSystem::RecordTricorderScan( int entityId, ResearchCategory cat, int amount )
{
	return RecordTricorderScanKey( MakeEntityScanKey( entityId, 0 ), cat, amount );
}

bool ProgressionSystem::HasScannedEntityKey( uint64_t entityKey ) const
{
	if ( entityKey == kInvalidScanKey )
	{
		return false;
	}
	return std::binary_search( scannedEntityKeys_.begin(), scannedEntityKeys_.end(), entityKey );
}

bool ProgressionSystem::HasScannedEntity( int entityId ) const
{
	return HasScannedEntityKey( MakeEntityScanKey( entityId, 0 ) );
}

int ProgressionSystem::GetScannedEntityCount() const
{
	return static_cast<int>( scannedEntityKeys_.size() );
}

void ProgressionSystem::UnlockModule( uint32_t moduleBit )
{
	unlockedModulesMask_ |= ( moduleBit & kAllWeaponModulesMask );
}

bool ProgressionSystem::PurchaseModule( uint32_t moduleBit )
{
	if ( moduleBit == 0u || IsModuleUnlocked( moduleBit ) )
	{
		return false;
	}
	for ( const WeaponModuleDef& def : kWeaponModules )
	{
		if ( def.bit == moduleBit )
		{
			int* pool = nullptr;
			switch ( def.category )
			{
			case ResearchCategory::Tech:     pool = &techData_; break;
			case ResearchCategory::Bio:      pool = &bioData_; break;
			case ResearchCategory::Tactical: pool = &tactData_; break;
			}
			if ( !pool || *pool < def.cost )
			{
				return false;
			}
			*pool -= def.cost;
			unlockedModulesMask_ |= def.bit;
			return true;
		}
	}
	return false;
}

bool ProgressionSystem::EquipModule( uint32_t moduleBit, bool equip )
{
	if ( moduleBit == 0u || ( moduleBit & ~kAllWeaponModulesMask ) != 0u )
	{
		return false;
	}
	if ( equip && ( unlockedModulesMask_ & moduleBit ) != moduleBit )
	{
		return false;
	}
	if ( equip )
	{
		equippedModulesMask_ |= moduleBit;
	}
	else
	{
		equippedModulesMask_ &= ~moduleBit;
	}
	return true;
}

bool ProgressionSystem::IsModuleUnlocked( uint32_t moduleBit ) const
{
	return ( unlockedModulesMask_ & moduleBit ) != 0u;
}

bool ProgressionSystem::IsModuleEquipped( uint32_t moduleBit ) const
{
	return ( equippedModulesMask_ & moduleBit ) != 0u;
}

void ProgressionSystem::UnlockPerk( uint32_t perkBit )
{
	perksMask_ |= ( perkBit & kAllOfficerPerksMask );
}

bool ProgressionSystem::PurchasePerk( uint32_t perkBit )
{
	if ( perkBit == 0u || HasPerk( perkBit ) )
	{
		return false;
	}
	for ( const OfficerPerkDef& def : kOfficerPerks )
	{
		if ( def.bit == perkBit )
		{
			int* pool = nullptr;
			switch ( def.category )
			{
			case ResearchCategory::Tech:     pool = &techData_; break;
			case ResearchCategory::Bio:      pool = &bioData_; break;
			case ResearchCategory::Tactical: pool = &tactData_; break;
			}
			if ( !pool || *pool < def.cost )
			{
				return false;
			}
			*pool -= def.cost;
			perksMask_ |= def.bit;
			return true;
		}
	}
	return false;
}

bool ProgressionSystem::HasPerk( uint32_t perkBit ) const
{
	return ( perksMask_ & perkBit ) != 0u;
}

void ProgressionSystem::UnlockSquadPerk( uint32_t squadBit )
{
	squadPerksMask_ |= squadBit;
}

bool ProgressionSystem::HasSquadPerk( uint32_t squadBit ) const
{
	return ( squadPerksMask_ & squadBit ) != 0u;
}

uint32_t ProgressionSystem::GetUnlockedModulesMask() const
{
	return unlockedModulesMask_;
}

uint32_t ProgressionSystem::GetEquippedModulesMask() const
{
	return equippedModulesMask_;
}

uint32_t ProgressionSystem::GetPerksMask() const
{
	return perksMask_;
}

uint32_t ProgressionSystem::GetSquadPerksMask() const
{
	return squadPerksMask_;
}

float ProgressionSystem::GetThermalCoolRateMultiplier() const
{
	float mult = 1.0f;
	if ( HasPerk( PERKBIT_THERMAL_VENTING ) )
	{
		mult += 0.25f;
	}
	if ( IsModuleEquipped( MODBIT_CRYO_HEAT_SINK ) )
	{
		mult += 0.20f;
	}
	return mult;
}

float ProgressionSystem::GetMagBootSpeedMultiplier() const
{
	float mult = 1.0f;
	if ( HasPerk( PERKBIT_MAGBOOT_EFFICIENCY ) )
	{
		mult += 0.25f;
	}
	if ( IsModuleEquipped( MODBIT_ZEROG_GYRO ) )
	{
		mult += 0.10f;
	}
	return mult;
}

float ProgressionSystem::GetTachyonRangeMultiplier() const
{
	return HasPerk( PERKBIT_TACHYON_BOOST ) ? 1.50f : 1.0f;
}

float ProgressionSystem::GetIncomingDamageMultiplier() const
{
	float mult = 1.0f;
	if ( HasPerk( PERKBIT_ADAPTIVE_SHIELDING ) )
	{
		mult *= 0.85f;
	}
	if ( HasPerk( PERKBIT_REINFORCED_ARMOR ) )
	{
		mult *= 0.90f;
	}
	return mult;
}

float ProgressionSystem::GetBioRegenRatePerSec() const
{
	return HasPerk( PERKBIT_BIO_REGEN ) ? 1.5f : 0.0f;
}

float ProgressionSystem::GetDamageOutputMultiplier() const
{
	float mult = 1.0f;
	if ( HasPerk( PERKBIT_COMBAT_REFLEX ) )
	{
		mult += 0.10f;
	}
	if ( IsModuleEquipped( MODBIT_CUTTING_CRYSTAL ) )
	{
		mult += 0.15f;
	}
	if ( IsModuleEquipped( MODBIT_QUANTUM_WARHEAD ) )
	{
		mult += 0.15f;
	}
	return mult;
}

float ProgressionSystem::GetStasisDurationMultiplier() const
{
	return HasPerk( PERKBIT_STASIS_AMPLIFIER ) ? 1.35f : 1.0f;
}

bool ProgressionSystem::SavePersistantBytes( std::vector<uint8_t>& out ) const
{
	out.clear();
	out.reserve( 40 );
	AppendU32( out, kProgBlobMagic );
	AppendU32( out, kProgBlobVersion );
	AppendU32( out, static_cast<uint32_t>( techData_ ) );
	AppendU32( out, static_cast<uint32_t>( bioData_ ) );
	AppendU32( out, static_cast<uint32_t>( tactData_ ) );
	AppendU32( out, unlockedModulesMask_ );
	AppendU32( out, equippedModulesMask_ );
	AppendU32( out, perksMask_ );
	AppendU32( out, squadPerksMask_ );
	return true;
}

bool ProgressionSystem::LoadPersistantBytes( const std::vector<uint8_t>& in )
{
	size_t cursor = 0;
	uint32_t magic = 0;
	uint32_t version = 0;
	uint32_t tech = 0;
	uint32_t bio = 0;
	uint32_t tact = 0;
	uint32_t unlocked = 0;
	uint32_t equipped = 0;
	uint32_t perks = 0;
	uint32_t squadPerks = 0;

	if ( !ReadU32( in, cursor, magic ) || magic != kProgBlobMagic )
	{
		return false;
	}
	if ( !ReadU32( in, cursor, version ) || version != kProgBlobVersion )
	{
		return false;
	}
	if ( !ReadU32( in, cursor, tech ) ||
		 !ReadU32( in, cursor, bio ) ||
		 !ReadU32( in, cursor, tact ) ||
		 !ReadU32( in, cursor, unlocked ) ||
		 !ReadU32( in, cursor, equipped ) ||
		 !ReadU32( in, cursor, perks ) ||
		 !ReadU32( in, cursor, squadPerks ) )
	{
		return false;
	}

	techData_ = std::max( 0, static_cast<int>( tech ) );
	bioData_ = std::max( 0, static_cast<int>( bio ) );
	tactData_ = std::max( 0, static_cast<int>( tact ) );
	unlockedModulesMask_ = unlocked & kAllWeaponModulesMask;
	equippedModulesMask_ = equipped & unlockedModulesMask_;
	perksMask_ = perks & kAllOfficerPerksMask;
	squadPerksMask_ = squadPerks;
	return true;
}

void ProgressionSystem::ArchivePersistant( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int version = static_cast<int>( kProgBlobVersion );
	arc.ArchiveInteger( &version );
	if ( arc.Loading() && ( !arc.NoErrors() || version != static_cast<int>( kProgBlobVersion ) ) )
	{
		if ( arc.NoErrors() )
		{
			arc.FileError( "ProgressionSystem::ArchivePersistant: invalid version %d", version );
		}
		return;
	}
	arc.ArchiveInteger( &techData_ );
	arc.ArchiveInteger( &bioData_ );
	arc.ArchiveInteger( &tactData_ );
	arc.ArchiveUnsigned( &unlockedModulesMask_ );
	arc.ArchiveUnsigned( &equippedModulesMask_ );
	arc.ArchiveUnsigned( &perksMask_ );
	arc.ArchiveUnsigned( &squadPerksMask_ );
	if ( arc.Loading() )
	{
		techData_ = std::max( 0, techData_ );
		bioData_ = std::max( 0, bioData_ );
		tactData_ = std::max( 0, tactData_ );
		unlockedModulesMask_ &= kAllWeaponModulesMask;
		equippedModulesMask_ &= unlockedModulesMask_;
		perksMask_ &= kAllOfficerPerksMask;
	}
#else
	(void)arc;
#endif
}

void ProgressionSystem::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	ArchivePersistant( arc );
	int scanCount = static_cast<int>( scannedEntityKeys_.size() );
	arc.ArchiveInteger( &scanCount );
	if ( arc.Loading() )
	{
		scannedEntityKeys_.clear();
		if ( !arc.NoErrors() || scanCount < 0 || scanCount > 32768 )
		{
			if ( arc.NoErrors() )
			{
				arc.FileError( "ProgressionSystem::Archive: invalid scan count %d", scanCount );
			}
			return;
		}
		scannedEntityKeys_.resize( static_cast<size_t>( scanCount ) );
	}
	for ( int i = 0; i < scanCount; ++i )
	{
		uint64_t& key = scannedEntityKeys_[static_cast<size_t>( i )];
		unsigned lo = static_cast<unsigned>( key & 0xFFFFFFFFULL );
		unsigned hi = static_cast<unsigned>( ( key >> 32 ) & 0xFFFFFFFFULL );
		arc.ArchiveUnsigned( &lo );
		arc.ArchiveUnsigned( &hi );
		if ( arc.Loading() )
		{
			key = ( static_cast<uint64_t>( hi ) << 32 ) | static_cast<uint64_t>( lo );
		}
	}
	if ( arc.Loading() )
	{
		std::sort( scannedEntityKeys_.begin(), scannedEntityKeys_.end() );
		scannedEntityKeys_.erase(
			std::unique( scannedEntityKeys_.begin(), scannedEntityKeys_.end() ),
			scannedEntityKeys_.end() );
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim
