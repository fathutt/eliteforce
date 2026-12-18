/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

This file is part of the OpenJK / DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation -- version 2 only, not
"or any later version".
===========================================================================
*/

// Filename:-	g_savegame.cpp
// SAV-21: Direct typed serialization via sg_export/sg_import (no save_field_t
// offsetof pointer-mutation tables, no (gclient_t*)-2 sentinel hack, no global
// strList / STRG chunk flood).
// ARC-87: Game-owned inter-level player transition capture/restore via
// df3CampaignPlayerState_t and opaque engine transition blob.

#include "script/game_script.h"
#include "cgame/cg_local.h"
#include "sim/df3_script_iface.h"
#include "sim/g_local.h"
#include "sim/g_save_ptrs.h"
#include "sim/g_save_codec.h"
#include "sim/g_campaign_state.h"
#include "sim/objectives.h"
#include "cgame/cg_camera.h"
#include "core/saved_game_helper.h"
#include "core/scope_guard.h"
#include "sim/g_game_hooks.h"

#include <cstring>
#include <vector>

extern void G_LoadSave_WriteMiscData(void);
extern void G_LoadSave_ReadMiscData(void);
extern void FX_Read( void );
extern void FX_Write( void );

void G_ResetSaveGameState( void )
{
}

// =========================================================================
// SAV-21: Typed pointer and string codecs called from sg_export / sg_import
// =========================================================================

static char* G_SaveAllocString( const char* str, char* original )
{
	if ( original && gi.bIsFromZone( original, TAG_G_ALLOC ) )
	{
		if ( !std::strcmp( original, str ) )
		{
			return original;
		}
		gi.Free( original );
	}
	return G_NewString( str );
}

static df3::SavedGameHelper G_MakeSavedGameHelper( void )
{
	df3::SavedGameHelper helper( ::gi.saved_game );
	helper.set_string_allocator( G_SaveAllocString );
	return helper;
}

namespace df3
{
namespace save_codec
{

void write_entity( SavedGameHelper& sg, const gentity_t* ent )
{
	int32_t idx = -1;
	if ( ent != nullptr )
	{
		const ptrdiff_t diff = ent - g_entities;
		if ( diff >= 0 && diff < MAX_GENTITIES )
		{
			idx = static_cast<int32_t>( diff );
		}
	}
	sg.write<int32_t>( idx );
}

void read_entity( SavedGameHelper& sg, gentity_t*& ent )
{
	int32_t idx = -1;
	sg.read<int32_t>( idx );
	if ( idx == -1 )
	{
		ent = nullptr;
		return;
	}
	if ( !DF3_SavePtrIndexValid( idx, MAX_GENTITIES ) )
	{
		G_Error( "SG: invalid entity pointer index %d (valid 0..%d)", idx, MAX_GENTITIES - 1 );
	}
	ent = g_entities + idx;
}

void write_group( SavedGameHelper& sg, const AIGroupInfo_t* grp )
{
	int32_t idx = -1;
	if ( grp != nullptr )
	{
		const int maxGroups = static_cast<int>( sizeof( level.groups ) / sizeof( level.groups[0] ) );
		const ptrdiff_t diff = grp - level.groups;
		if ( diff >= 0 && diff < maxGroups )
		{
			idx = static_cast<int32_t>( diff );
		}
	}
	sg.write<int32_t>( idx );
}

void read_group( SavedGameHelper& sg, AIGroupInfo_t*& grp )
{
	int32_t idx = -1;
	sg.read<int32_t>( idx );
	if ( idx == -1 )
	{
		grp = nullptr;
		return;
	}
	const int maxGroups = static_cast<int>( sizeof( level.groups ) / sizeof( level.groups[0] ) );
	if ( !DF3_SavePtrIndexValid( idx, maxGroups ) )
	{
		G_Error( "SG: invalid AI group pointer index %d (valid 0..%d)", idx, maxGroups - 1 );
	}
	grp = level.groups + idx;
}

void write_item( SavedGameHelper& sg, const gitem_t* item )
{
	int32_t idx = -1;
	if ( item != nullptr )
	{
		idx = static_cast<int32_t>( item - bg_itemlist );
	}
	sg.write<int32_t>( idx );
}

void read_item( SavedGameHelper& sg, gitem_t*& item )
{
	int32_t idx = -1;
	sg.read<int32_t>( idx );
	if ( idx == -1 )
	{
		item = nullptr;
		return;
	}
	if ( !DF3_SavePtrIndexValid( idx, bg_numItems ) )
	{
		G_Error( "SG: invalid item pointer index %d (valid 0..%d)", idx, bg_numItems - 1 );
	}
	item = &bg_itemlist[idx];
}

void write_vehinfo( SavedGameHelper& sg, const vehicleInfo_t* vi )
{
	int32_t idx = -1;
	if ( vi != nullptr )
	{
		idx = static_cast<int32_t>( vi - g_vehicleInfo );
	}
	sg.write<int32_t>( idx );
}

void read_vehinfo( SavedGameHelper& sg, vehicleInfo_t*& vi )
{
	int32_t idx = -1;
	sg.read<int32_t>( idx );
	if ( idx == -1 )
	{
		vi = nullptr;
		return;
	}
	if ( !DF3_SavePtrIndexValid( idx, numVehicles ) )
	{
		G_Error( "SG: invalid vehicleInfo pointer index %d (valid 0..%d)", idx, numVehicles - 1 );
	}
	vi = &g_vehicleInfo[idx];
}

// Client reference kind tag: 0 = null, 1 = level.clients[idx], 2 = NPC private client.
enum : int8_t
{
	CLIENT_REF_NONE = 0,
	CLIENT_REF_PLAYER = 1,
	CLIENT_REF_NPC = 2,
};

void write_client_ref( SavedGameHelper& sg, const gclient_t* client, int entNum )
{
	if ( client == nullptr )
	{
		sg.write<int8_t>( CLIENT_REF_NONE );
		return;
	}
	if ( entNum < MAX_CLIENTS )
	{
		sg.write<int8_t>( CLIENT_REF_PLAYER );
		sg.write<int32_t>( static_cast<int32_t>( client - level.clients ) );
	}
	else
	{
		sg.write<int8_t>( CLIENT_REF_NPC );
	}
}

void read_client_ref( SavedGameHelper& sg, gclient_t*& client, bool& hasNpcClient, int entNum )
{
	int8_t kind = CLIENT_REF_NONE;
	sg.read<int8_t>( kind );
	client = nullptr;
	hasNpcClient = false;

	if ( kind == CLIENT_REF_NONE )
	{
		return;
	}
	if ( kind == CLIENT_REF_PLAYER )
	{
		int32_t idx = -1;
		sg.read<int32_t>( idx );
		if ( !DF3_SaveClientIndexValid( idx, level.maxclients, 0 ) )
		{
			G_Error( "SG: invalid client pointer index %d (valid 0..%d)", idx, level.maxclients - 1 );
		}
		client = level.clients + idx;
		return;
	}
	if ( kind == CLIENT_REF_NPC )
	{
		if ( entNum < MAX_CLIENTS )
		{
			G_Error( "SG: player entity %d cannot carry NPC client chunk", entNum );
		}
		hasNpcClient = true;
		return;
	}
	G_Error( "SG: invalid client reference tag %d", static_cast<int>( kind ) );
}

} // namespace save_codec
} // namespace df3

// =========================================================================
// ARC-87: In-memory ISavedGame for inter-level player transition state
// =========================================================================

namespace
{
class MemorySavedGame final : public df3::ISavedGame
{
public:
	MemorySavedGame() = default;
	explicit MemorySavedGame( const uint8_t* data, int size )
		: buf_( data, data + size ), offset_( 0 ), failed_( false ) {}

	bool read_chunk( const uint32_t ) override { failed_ = true; return false; }
	bool is_all_data_read() const override { return offset_ == static_cast<int>( buf_.size() ); }
	void ensure_all_data_read() override { if ( !is_all_data_read() ) failed_ = true; }
	bool write_chunk( const uint32_t ) override { failed_ = true; return false; }

	bool read( void* dst_data, int dst_size ) override
	{
		if ( failed_ || dst_size < 0 || offset_ + dst_size > static_cast<int>( buf_.size() ) )
		{
			failed_ = true;
			return false;
		}
		if ( dst_size > 0 )
		{
			std::memcpy( dst_data, buf_.data() + offset_, static_cast<size_t>( dst_size ) );
			offset_ += dst_size;
		}
		return true;
	}

	bool write( const void* src_data, int src_size ) override
	{
		if ( failed_ || src_size < 0 )
		{
			failed_ = true;
			return false;
		}
		if ( src_size > 0 )
		{
			const uint8_t* p = static_cast<const uint8_t*>( src_data );
			buf_.insert( buf_.end(), p, p + src_size );
		}
		return true;
	}

	bool skip( int count ) override
	{
		if ( failed_ || count < 0 || offset_ + count > static_cast<int>( buf_.size() ) )
		{
			failed_ = true;
			return false;
		}
		offset_ += count;
		return true;
	}

	void save_buffer() override {}
	void load_buffer() override {}
	const void* get_buffer_data() const override { return buf_.empty() ? nullptr : buf_.data(); }
	int get_buffer_size() const override { return static_cast<int>( buf_.size() ); }
	int get_buffer_offset() const override { return offset_; }
	void reset_buffer() override { buf_.clear(); offset_ = 0; failed_ = false; }
	void reset_buffer_offset() override { offset_ = 0; }
	bool is_failed() const override { return failed_; }
	void clear_error() override { failed_ = false; }
	void throw_error() override { failed_ = true; }

private:
	std::vector<uint8_t> buf_;
	int offset_ = 0;
	bool failed_ = false;
};
} // namespace

void G_CapturePlayerTransition( void )
{
	if ( !g_entities[0].inuse || !g_entities[0].client )
	{
		gi.SetTransitionState( nullptr, 0 );
		return;
	}

	const playerState_t& ps = g_entities[0].client->ps;
	df3CampaignPlayerState_t state{};

	state.health = ps.stats[STAT_HEALTH];
	state.armor = ps.stats[STAT_ARMOR];
	state.weapons = ps.stats[STAT_WEAPONS];
	state.items = ps.stats[STAT_ITEMS];
	state.weapon = ps.weapon;
	state.weaponstate = ps.weaponstate;
	state.batteryCharge = ps.batteryCharge;
	state.batteryChargeSub = ps.batteryChargeSub;
	VectorCopy( ps.viewangles, state.viewangles );

	state.forcePowersKnown = ps.forcePowersKnown;
	state.forcePower = ps.forcePower;
	state.forcePowerMax = ps.forcePowerMax;
	state.forcePowerRegenRate = ps.forcePowerRegenRate;
	state.forcePowerRegenAmount = ps.forcePowerRegenAmount;

	for ( int s = 0; s < MAX_SABERS; s++ )
	{
		if ( ps.saber[s].name && ps.saber[s].name[0] )
		{
			Q_strncpyz( state.saberName[s], ps.saber[s].name, sizeof( state.saberName[s] ) );
		}
		for ( int j = 0; j < MAX_BLADES; j++ )
		{
			state.saberBladeActive[s][j] = ps.saber[s].blade[j].active ? 1 : 0;
			state.saberBladeColor[s][j] = static_cast<int32_t>( ps.saber[s].blade[j].color );
		}
	}

	state.saberStylesKnown = ps.saberStylesKnown;
	state.saberAnimLevel = ps.saberAnimLevel;
	state.saberLockEnemy = ps.saberLockEnemy;
	state.saberLockTime = ps.saberLockTime;

	for ( int i = 0; i < AMMO_MAX; i++ )
	{
		state.ammo[i] = ps.ammo[i];
	}
	for ( int i = 0; i < INV_MAX; i++ )
	{
		state.inventory[i] = ps.inventory[i];
	}
	for ( int i = 0; i < NUM_FORCE_POWERS; i++ )
	{
		state.forcePowerLevel[i] = ps.forcePowerLevel[i];
	}
	state.rpg = g_entities[0].client->sess.rpg;

	MemorySavedGame mem;
	df3::SavedGameHelper sg( &mem );
	state.sg_export( sg );
	if ( mem.is_failed() )
	{
		gi.SetTransitionState( nullptr, 0 );
		return;
	}
	gi.SetTransitionState( mem.get_buffer_data(), mem.get_buffer_size() );
}

bool G_LoadPlayerTransition( df3CampaignPlayerState_t& out )
{
	std::memset( &out, 0, sizeof( out ) );
	const int size = gi.GetTransitionState( nullptr, 0 );
	if ( size <= 0 || size > 65536 )
	{
		return false;
	}
	std::vector<uint8_t> buf( static_cast<size_t>( size ) );
	if ( gi.GetTransitionState( buf.data(), size ) != size )
	{
		return false;
	}
	MemorySavedGame mem( buf.data(), size );
	df3::SavedGameHelper sg( &mem );
	out.sg_import( sg );
	return !mem.is_failed() && mem.is_all_data_read();
}

// =========================================================================
// Level / Entity Save & Load
// =========================================================================

static void WriteLevelLocals( void )
{
	df3::SavedGameHelper saved_game = G_MakeSavedGameHelper();
	saved_game.reset_buffer();
	level.sg_export( saved_game );
	saved_game.write_chunk( INT_ID('L', 'V', 'L', 'C') );
}

static void ReadLevelLocals( void )
{
	gclient_t* pClients = level.clients;

	df3::SavedGameHelper saved_game = G_MakeSavedGameHelper();
	saved_game.read_chunk( INT_ID('L', 'V', 'L', 'C') );
	level.sg_import( saved_game );
	saved_game.ensure_all_data_read();

	level.clients = pClients;
}

static void WriteGEntities( qboolean qbAutosave )
{
	int iCount = 0;
	const int limit = qbAutosave ? 1 : globals.num_entities;

	for ( int i = 0; i < limit; i++ )
	{
		if ( g_entities[i].inuse )
		{
			iCount++;
		}
	}

	df3::SavedGameHelper saved_game = G_MakeSavedGameHelper();

	saved_game.write_chunk<int32_t>(
		INT_ID('N', 'M', 'E', 'D'),
		iCount );

	for ( int i = 0; i < limit; i++ )
	{
		gentity_t* ent = &g_entities[i];
		if ( !ent->inuse )
		{
			continue;
		}

		saved_game.write_chunk<int32_t>(
			INT_ID('E', 'D', 'N', 'M'),
			i );

		saved_game.reset_buffer();
		ent->sg_export( saved_game, ent->linked );
		saved_game.write_chunk( INT_ID('G', 'E', 'N', 'T') );

		if ( ent->NPC )
		{
			saved_game.reset_buffer();
			ent->NPC->sg_export( saved_game );
			saved_game.write_chunk( INT_ID('G', 'N', 'P', 'C') );
		}

		if ( ent->client && i >= MAX_CLIENTS )
		{
			saved_game.reset_buffer();
			ent->client->sg_export( saved_game );
			saved_game.write_chunk( INT_ID('G', 'C', 'L', 'I') );
		}

		if ( ent->parms )
		{
			saved_game.write_chunk(
				INT_ID('P', 'A', 'R', 'M'),
				*ent->parms );
		}

		if ( ent->m_pVehicle )
		{
			saved_game.reset_buffer();
			ent->m_pVehicle->sg_export( saved_game );
			saved_game.write_chunk( INT_ID('V', 'H', 'I', 'C') );
		}

		gi.G2API_SaveGhoul2Models( ent->ghoul2 );
	}

	TIMER_Save();

	if ( !qbAutosave )
	{
		df3::script::SaveVmState( ::gi.saved_game );

		static int iBlah = 1234;
		saved_game.write_chunk<int32_t>(
			INT_ID('I', 'C', 'O', 'K'),
			iBlah );

		WriteInUseBits();
	}
}

static void ReadGEntities( qboolean qbAutosave )
{
	int iCount = 0;

	df3::SavedGameHelper saved_game = G_MakeSavedGameHelper();

	saved_game.read_chunk<int32_t>(
		INT_ID('N', 'M', 'E', 'D'),
		iCount );

	if ( iCount < 0 || iCount > MAX_GENTITIES )
	{
		G_Error( "SG: invalid NMED entity count %d (valid 0..%d)", iCount, MAX_GENTITIES );
	}

	int iPreviousEntRead = -1;
	for ( int i = 0; i < iCount; i++ )
	{
		int iEntIndex = 0;

		saved_game.read_chunk<int32_t>(
			INT_ID('E', 'D', 'N', 'M'),
			iEntIndex );

		if ( iEntIndex <= iPreviousEntRead || iEntIndex >= MAX_GENTITIES )
		{
			G_Error( "save game: entity %d after entity %d (limit %d)\n", iEntIndex, iPreviousEntRead, MAX_GENTITIES );
		}

		if ( iEntIndex >= globals.num_entities )
		{
			globals.num_entities = iEntIndex + 1;
		}

		if ( iPreviousEntRead != iEntIndex - 1 )
		{
			for ( int j = iPreviousEntRead + 1; j != iEntIndex; j++ )
			{
				if ( g_entities[j].inuse )
				{
					G_FreeEntity( &g_entities[j] );
				}
			}
		}
		iPreviousEntRead = iEntIndex;

		gentity_t* pEnt = &g_entities[iEntIndex];
		gNPC_t* origNpc = pEnt->NPC;
		gclient_t* origClient = pEnt->client;
		parms_t* origParms = pEnt->parms;
		Vehicle_t* origVehicle = pEnt->m_pVehicle;

		gi.unlinkentity( pEnt );
		Df3Game()->FreeEntity( pEnt );
		gi.G2API_LoadSaveCodeDestructGhoul2Info( pEnt->ghoul2 );
		pEnt->ghoul2.kill();

		// BEN-109: If any sub-chunk throws ERR_DROP before G2API_LoadGhoul2Models
		// completes, clear the partially loaded entity so ShutdownGame unwinds cleanly.
		bool entLoadCommitted = false;
		df3::ScopeGuard entLoadRollback( [pEnt, &entLoadCommitted]() {
			if ( !entLoadCommitted )
			{
				pEnt->ghoul2.kill();
				pEnt->NPC = nullptr;
				pEnt->parms = nullptr;
				pEnt->m_pVehicle = nullptr;
				pEnt->client = nullptr;
				pEnt->inuse = qfalse;
			}
		} );

		df3::GEntitySubChunks sub{};
		saved_game.read_chunk( INT_ID('G', 'E', 'N', 'T') );
		pEnt->sg_import( saved_game, sub );
		saved_game.ensure_all_data_read();
		pEnt->ghoul2.kill();

		if ( sub.hasNpc )
		{
			gNPC_t tempNPC{};
			saved_game.read_chunk( INT_ID('G', 'N', 'P', 'C') );
			tempNPC.sg_import( saved_game );
			saved_game.ensure_all_data_read();

			pEnt->NPC = origNpc ? origNpc : static_cast<gNPC_t*>( G_Alloc( sizeof( *pEnt->NPC ) ) );
			*pEnt->NPC = tempNPC;
		}
		else if ( origNpc && gi.bIsFromZone( origNpc, TAG_G_ALLOC ) )
		{
			gi.Free( origNpc );
		}

		if ( sub.hasNpcClient )
		{
			if ( iEntIndex < MAX_CLIENTS )
			{
				G_Error( "SG: player entity %d cannot carry NPC client chunk", iEntIndex );
			}
			gclient_t tempGClient{};
			if ( origClient )
			{
				tempGClient = *origClient;
			}
			saved_game.read_chunk( INT_ID('G', 'C', 'L', 'I') );
			tempGClient.sg_import( saved_game );
			saved_game.ensure_all_data_read();

			pEnt->client = origClient ? origClient : static_cast<gclient_t*>( G_Alloc( sizeof( *pEnt->client ) ) );
			*pEnt->client = tempGClient;

			if ( pEnt->s.number )
			{
				Game_SaveGamePostLoadNPCClient( pEnt );
			}
		}
		else if ( iEntIndex >= MAX_CLIENTS && origClient &&
			gi.bIsFromZone( origClient, TAG_G_ALLOC ) )
		{
			gi.Free( origClient );
		}

		if ( sub.hasParms )
		{
			parms_t tempParms{};
			saved_game.read_chunk( INT_ID('P', 'A', 'R', 'M'), tempParms );

			pEnt->parms = origParms ? origParms : static_cast<parms_t*>( G_Alloc( sizeof( *pEnt->parms ) ) );
			*pEnt->parms = tempParms;
		}
		else if ( origParms && gi.bIsFromZone( origParms, TAG_G_ALLOC ) )
		{
			gi.Free( origParms );
		}

		if ( sub.hasVehicle )
		{
			Vehicle_t tempVehicle{};
			saved_game.read_chunk( INT_ID('V', 'H', 'I', 'C') );
			tempVehicle.sg_import( saved_game );
			saved_game.ensure_all_data_read();

			pEnt->m_pVehicle = origVehicle
				? origVehicle
				: static_cast<Vehicle_t*>( gi.Malloc( sizeof( Vehicle_t ), TAG_G_ALLOC, qfalse ) );
			*pEnt->m_pVehicle = tempVehicle;
		}
		else if ( origVehicle && gi.bIsFromZone( origVehicle, TAG_G_ALLOC ) )
		{
			gi.Free( origVehicle );
		}

		saved_game.read_chunk( INT_ID('G', 'H', 'L', '2') );
		gi.G2API_LoadGhoul2Models( pEnt->ghoul2, nullptr );
		entLoadCommitted = true;

		if ( pEnt->s.eType == ET_MOVER && pEnt->s.loopSound > 0 )
		{
			if ( VALIDSTRING( pEnt->soundSet ) )
			{
				extern int BMS_MID;
				pEnt->s.loopSound = CAS_GetBModelSound( pEnt->soundSet, BMS_MID );
				if ( pEnt->s.loopSound == -1 )
				{
					pEnt->s.loopSound = 0;
				}
			}
		}

		Game_SaveGamePostLoadEntity( pEnt );

		const qboolean qbLinked = pEnt->linked;
		pEnt->linked = qfalse;
		if ( qbLinked )
		{
			gi.linkentity( pEnt );
		}
	}

	TIMER_Load();

	if ( !qbAutosave )
	{
		for ( int i = iPreviousEntRead + 1; i < globals.num_entities; i++ )
		{
			if ( g_entities[i].inuse )
			{
				G_FreeEntity( &g_entities[i] );
			}
		}

		Df3Game()->ClearEntityList();

		if ( !df3::script::LoadVmState( ::gi.saved_game ) )
		{
			G_Error( "SG: failed to load dfscript VM state from saved game" );
		}

		static int iBlah = 1234;
		saved_game.read_chunk<int32_t>(
			INT_ID('I', 'C', 'O', 'K'),
			iBlah );

		ReadInUseBits();
	}
}

void WriteLevel( qboolean qbAutosave )
{
	df3::SavedGameHelper saved_game = G_MakeSavedGameHelper();

	if ( !qbAutosave )
	{
		assert( level.maxclients == 1 );
		saved_game.reset_buffer();
		level.clients[0].sg_export( saved_game );
		saved_game.write_chunk( INT_ID('G', 'C', 'L', 'I') );
		WriteLevelLocals();
	}

	OBJ_SaveObjectiveData();
	FX_Write();

	WriteGEntities( qbAutosave );
	Df3Game()->VariableSave();
	G_LoadSave_WriteMiscData();

	extern void CG_WriteTheEvilCGHackStuff(void);
	CG_WriteTheEvilCGHackStuff();

	static int iDONE = 1234;
	saved_game.write_chunk<int32_t>(
		INT_ID('D', 'O', 'N', 'E'),
		iDONE );
}

void ReadLevel( qboolean qbAutosave, qboolean qbLoadTransition )
{
	df3::SavedGameHelper saved_game = G_MakeSavedGameHelper();

	if ( qbLoadTransition || !qbAutosave )
	{
		assert( qbLoadTransition || level.maxclients == 1 );

		gclient_t GClient{};
		if ( !qbLoadTransition )
		{
			GClient = level.clients[0];
		}
		saved_game.read_chunk( INT_ID('G', 'C', 'L', 'I') );
		GClient.sg_import( saved_game );
		saved_game.ensure_all_data_read();

		if ( !qbLoadTransition )
		{
			level.clients[0] = GClient;
		}
		ReadLevelLocals();
	}

	if ( qbLoadTransition )
	{
		saved_game.read_chunk( INT_ID('O', 'B', 'J', 'T') );
	}
	else
	{
		OBJ_LoadObjectiveData();
	}

	FX_Read();

	ReadGEntities( qbAutosave );
	Df3Game()->VariableLoad();
	G_LoadSave_ReadMiscData();

	extern void CG_ReadTheEvilCGHackStuff(void);
	CG_ReadTheEvilCGHackStuff();

	static int iDONE = 1234;
	saved_game.read_chunk<int32_t>(
		INT_ID('D', 'O', 'N', 'E'),
		iDONE );
}

extern int64_t killPlayerTimer;
qboolean GameAllowedToSaveHere( void )
{
	return (qboolean)( !in_camera && !killPlayerTimer );
}
