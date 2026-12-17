/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_G_SAVE_CODEC_H
#define DF3_G_SAVE_CODEC_H

// SAV-21: Typed pointer serialization for saved-game structs.
// Replaces the legacy 5 save_field_t offsetof tables and the (gclient_t*)-2
// sentinel hack with explicit typed indexers called directly from sg_export
// and sg_import.

#include "core/saved_game_helper_fwd.h"

struct gentity_s;
typedef struct gentity_s gentity_t;
class gclient_t;
class AIGroupInfo_t;
struct gitem_s;
typedef struct gitem_s gitem_t;
struct vehicleInfo_s;
typedef struct vehicleInfo_s vehicleInfo_t;

namespace df3
{

// Explicit sub-chunk presence flags read/written for gentity_t without storing
// sentinel pointers ((gNPC_t*)1, (gclient_t*)-2, etc.) inside live struct fields.
struct GEntitySubChunks
{
	bool hasNpc = false;
	bool hasNpcClient = false;
	bool hasParms = false;
	bool hasVehicle = false;
};

namespace save_codec
{
	void write_entity( SavedGameHelper& sg, const gentity_t* ent );
	void read_entity( SavedGameHelper& sg, gentity_t*& ent );

	void write_group( SavedGameHelper& sg, const AIGroupInfo_t* grp );
	void read_group( SavedGameHelper& sg, AIGroupInfo_t*& grp );

	void write_item( SavedGameHelper& sg, const gitem_t* item );
	void read_item( SavedGameHelper& sg, gitem_t*& item );

	void write_vehinfo( SavedGameHelper& sg, const vehicleInfo_t* vi );
	void read_vehinfo( SavedGameHelper& sg, vehicleInfo_t*& vi );

	// Encodes gentity_t::client as a typed tag (0=none, 1=player client index,
	// 2=NPC private client) instead of the legacy (gclient_t*)-2 sentinel.
	void write_client_ref( SavedGameHelper& sg, const gclient_t* client, int entNum );
	void read_client_ref( SavedGameHelper& sg, gclient_t*& client, bool& hasNpcClient, int entNum );
} // namespace save_codec

} // namespace df3

#endif // DF3_G_SAVE_CODEC_H
