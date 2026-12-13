/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// Filename:-	g_savegame.cpp

#include "script/game_script.h"
#include "cgame/cg_local.h"
#include "sim/Q3_Interface.h"
#include "sim/g_local.h"
#include "sim/g_save_ptrs.h"
#include "sim/fields.h"
#include "sim/objectives.h"
#include "cgame/cg_camera.h"
#include "core/sstring.h"
#include "core/saved_game_helper.h"
#include "core/scope_guard.h"
#include "sim/g_game_hooks.h"

#include <string>
#include <vector>

extern void OBJ_LoadTacticalInfo(void);

extern void G_LoadSave_WriteMiscData(void);
extern void G_LoadSave_ReadMiscData(void);
extern void FX_Read( void );
extern void FX_Write( void );


static const save_field_t savefields_gEntity[] =
{
	{strFOFS(client),			F_GCLIENT},
	{strFOFS(owner),			F_GENTITY},
	{strFOFS(classname),		F_STRING},
	{strFOFS(model),			F_STRING},
	{strFOFS(model2),			F_STRING},
//	{strFOFS(model3),			F_STRING}, - MCG
	{strFOFS(nextTrain),		F_GENTITY},
	{strFOFS(prevTrain),		F_GENTITY},
	{strFOFS(message),			F_STRING},
	{strFOFS(target),			F_STRING},
	{strFOFS(target2),			F_STRING},
	{strFOFS(target3),			F_STRING},
	{strFOFS(target4),			F_STRING},
	{strFOFS(targetJump),		F_STRING},
	{strFOFS(fullName),			F_STRING},
	{strFOFS(targetname),		F_STRING},
	{strFOFS(team),				F_STRING},
	{strFOFS(roff),				F_STRING},
//	{strFOFS(target_ent),		F_GENTITY}, - MCG
	{strFOFS(chain),			F_GENTITY},
	{strFOFS(enemy),			F_GENTITY},
	{strFOFS(activator),		F_GENTITY},
	{strFOFS(teamchain),		F_GENTITY},
	{strFOFS(teammaster),		F_GENTITY},
	{strFOFS(item),				F_ITEM},
	{strFOFS(NPC_type),			F_STRING},
	{strFOFS(closetarget),		F_STRING},
	{strFOFS(opentarget),		F_STRING},
	{strFOFS(paintarget),		F_STRING},
	{strFOFS(NPC_targetname),	F_STRING},
	{strFOFS(NPC_target),		F_STRING},
	{strFOFS(ownername),		F_STRING},
	{strFOFS(lastEnemy),		F_GENTITY},
	{strFOFS(behaviorSet),		F_BEHAVIORSET},
	{strFOFS(script_targetname),F_STRING},
	{strFOFS(m_iIcarusID),		F_NULL},
	{strFOFS(NPC),				F_BOOLPTR},
	{strFOFS(soundSet),			F_STRING},
	{strFOFS(cameraGroup),		F_STRING},
	{strFOFS(parms),			F_BOOLPTR},
	{strFOFS(m_pVehicle),		F_BOOLPTR},

	{NULL, 0, F_IGNORE}
};

static const save_field_t savefields_gNPC[] =
{
//	{strNPCOFS(pendingEnemy),		F_GENTITY},
	{strNPCOFS(touchedByPlayer),	F_GENTITY},
	{strNPCOFS(aimingBeam),			F_GENTITY},
	{strNPCOFS(eventOwner),			F_GENTITY},
	{strNPCOFS(coverTarg),			F_GENTITY},
	{strNPCOFS(tempGoal),			F_GENTITY},
	{strNPCOFS(goalEntity),			F_GENTITY},
	{strNPCOFS(lastGoalEntity),		F_GENTITY},
	{strNPCOFS(eventualGoal),		F_GENTITY},
	{strNPCOFS(captureGoal),		F_GENTITY},
	{strNPCOFS(defendEnt),			F_GENTITY},
	{strNPCOFS(greetEnt),			F_GENTITY},
	{strNPCOFS(group),				F_GROUP},
	{strNPCOFS(blockedEntity),		F_GENTITY},
	{strNPCOFS(blockedTargetEntity),F_GENTITY},
	{strNPCOFS(jumpTarget),			F_GENTITY},
	{strNPCOFS(watchTarget),		F_GENTITY},
	{NULL, 0, F_IGNORE}
};

static const save_field_t savefields_LevelLocals[] =
{
	// A LIVE HEAP POINTER, TRUNCATED TO THIRTY-TWO BITS, WAS GOING INTO THE FILE.
	//
	// level.clients is written by sg_export as an int32 and was in no table, so
	// what reached every save was the bottom half of an address. It is put back
	// by hand after the read - "level.clients = pClients" in ReadLevelLocals -
	// so nothing depended on the value, and that is exactly why nobody looked
	// at it for twenty years.
	//
	// Two things were wrong with leaving it. It is an address, in a file players
	// send each other. And it made a save file UNREPRODUCIBLE: the same game
	// state saved twice gives two different files, so no check can ever compare
	// one save against another. That was not a theory - it is how this was
	// found. Three runs of one build gave one size and three of another gave a
	// size twelve bytes different, and the run-length coder was reacting to an
	// address that moved when the size of a global changed.
	//
	// F_NULL is the type for exactly this: the writer stores NULL over it and
	// the reader leaves it alone for the hand restore to fix.
	{strLLOFS(clients),			F_NULL},
	{strLLOFS(locationHead),	F_GENTITY},
	{strLLOFS(alertEvents),		F_ALERTEVENT},
	{strLLOFS(groups),			F_AIGROUPS},
	{strLLOFS(knownAnimFileSets),F_ANIMFILESETS},
	{strLLOFS(mTargetAdjust),	F_NULL},
	{NULL, 0, F_IGNORE}
};

static const save_field_t savefields_gVHIC[] =
{
	{strVHICOFS(m_pPilot),			F_GENTITY},
	{strVHICOFS(m_pOldPilot),		F_GENTITY},
	{strVHICOFS(m_pDroidUnit),		F_GENTITY},
	{strVHICOFS(m_pParentEntity),	F_GENTITY},

	//m_ppPassengers	//!ptr array?!
	{strVHICOFS(m_pVehicleInfo),	F_VEHINFO}, //!another ptr! store name field instead and re-hook on load?

	{NULL, 0, F_IGNORE}
};

static const save_field_t savefields_gClient[] =
{
	// The same pointers in both games, in the same order (save format 20).
	// Academy saved only the saber names - the model, skin and broken-saber
	// strings are "stomped over by specific code elsewhere" on load and go into
	// the file as NULL (SG_ForgetSaberPointers) - and Outcast saved the first
	// saber's model; both are here, and a NULL string costs nothing.
	{strCLOFS(ps.saber[0].name),F_STRING},
	{strCLOFS(ps.saber[0].model),F_STRING},
	{strCLOFS(ps.saber[1].name),F_STRING},
	{strCLOFS(squadname),		F_STRING},
	{strCLOFS(team_leader),		F_GENTITY},
	{strCLOFS(leader),			F_GENTITY},
	{strCLOFS(follower),		F_GENTITY},
	{strCLOFS(formationGoal),	F_GENTITY},
	{strCLOFS(clientInfo.customBasicSoundDir),F_STRING},
	{strCLOFS(clientInfo.customCombatSoundDir),F_STRING},
	{strCLOFS(clientInfo.customExtraSoundDir),F_STRING},
	{strCLOFS(clientInfo.customJediSoundDir),F_STRING},

	{NULL, 0, F_IGNORE}
};

// TODO FIXME mrwonko: this has no business being a global variable. WTF Raven?
// THE STRING LIST KEEPS THE WHOLE STRING (FND-12, AUD-06). It was a list of
// sstring_t, which holds 63 characters: GetStringNum recorded strlen + 1 in the
// field and the writer then wrote the truncated copy, so any string field
// longer than that made a save that could not be loaded back.
static std::list<std::string> strList;

void G_ResetSaveGameState( void )
{
	strList.clear();
}


/////////// char * /////////////
//
//
static int GetStringNum(const char *psString)
{
	assert( psString != (char *)0xcdcdcdcd );

	// NULL ptrs I'll write out as a strlen of -1...
	//
	if (!psString)
	{
		return -1;
	}

	strList.push_back( psString );
	return strlen(psString) + 1;	// this gives us the chunk length for the reader later
}

static char *GetStringPtr(int iStrlen, char *psOriginal/*may be NULL*/)
{
	if (iStrlen != -1)
	{
		// A LENGTH FROM THE FILE IS CHECKED BEFORE IT IS USED (FND-11, AUD-06).
		// It came out of the field itself and went into a 768-byte stack
		// buffer guarded by an assert, which is nothing in a release build: a
		// save could write as far past the stack as it liked. And the bytes
		// need not end in a zero, which strcmp and G_NewString then assumed.
		// Sized to the string now, refused loudly when it is not a string.
		if ( iStrlen < 1 || iStrlen > 65536 )
		{
			G_Error( "save game: a string field claims %d byte(s)\n", iStrlen );
		}
		std::vector<char> buffer( iStrlen );
		char *sString = buffer.data();

		df3::SavedGameHelper saved_game(
			::gi.saved_game);

		saved_game.read_chunk(
			INT_ID('S', 'T', 'R', 'G'),
			sString,
			iStrlen);

		if ( sString[iStrlen - 1] != '\0' )
		{
			G_Error( "save game: a string of %d byte(s) does not end in a zero\n", iStrlen );
		}

		// TAG_G_ALLOC is always blown away, we can never recycle
		if (psOriginal && gi.bIsFromZone(psOriginal, TAG_G_ALLOC)) {
			if (!strcmp(psOriginal,sString))
			{//it's a legal ptr and they're the same so let's just reuse it instead of free/alloc
				return psOriginal;
			}
			gi.Free(psOriginal);
		}

		return G_NewString(sString);
	}

	return NULL;
}
//
//
////////////////////////////////




/////////// gentity_t * ////////
//
//
static intptr_t GetGEntityNum(gentity_t* ent)
{
	assert( ent != (gentity_t *) 0xcdcdcdcd);

	if (ent == NULL)
	{
		return -1;
	}

	// note that I now validate the return value (to avoid triggering asserts on re-load) because of the
	//	way that the level_locals_t alertEvents struct contains a count of which ones are valid, so I'm guessing
	//	that some of them aren't (valid)...
	//
	ptrdiff_t iReturnIndex = ent - g_entities;

	if (iReturnIndex < 0 || iReturnIndex >= MAX_GENTITIES)
	{
		iReturnIndex = -1;	// will get a NULL ptr on reload
	}
	return iReturnIndex;
}

static gentity_t *GetGEntityPtr(intptr_t iEntNum)
{
	if (iEntNum == -1)
	{
		return NULL;
	}
	if (!DF3_SavePtrIndexValid(iEntNum, MAX_GENTITIES))
	{
		G_Error("SG: invalid entity pointer index %lld (valid 0..%d)",
			static_cast<long long>(iEntNum), MAX_GENTITIES - 1);
	}
	return (g_entities + iEntNum);
}
//
//
////////////////////////////////



static intptr_t GetGroupNumber(AIGroupInfo_t *pGroup)
{
	assert( pGroup != (AIGroupInfo_t *) 0xcdcdcdcd);

	if (pGroup == NULL)
	{
		return -1;
	}

	int iReturnIndex = pGroup - level.groups;
	if (iReturnIndex < 0 || iReturnIndex >= (int)(sizeof(level.groups) / sizeof(level.groups[0])) )
	{
		iReturnIndex = -1;	// will get a NULL ptr on reload
	}
	return iReturnIndex;
}

static AIGroupInfo_t *GetGroupPtr(intptr_t iGroupNum)
{
	if (iGroupNum == -1)
	{
		return NULL;
	}
	const int maxGroups = (int)(sizeof(level.groups) / sizeof(level.groups[0]));
	if (!DF3_SavePtrIndexValid(iGroupNum, maxGroups))
	{
		G_Error("SG: invalid AI group pointer index %lld (valid 0..%d)",
			static_cast<long long>(iGroupNum), maxGroups - 1);
	}
	return (level.groups + iGroupNum);
}



/////////// gclient_t * ////////
//
//
static intptr_t GetGClientNum(gclient_t *c, gentity_t *ent)
{
	// unfortunately, I now need to see if this is a INT_ID('r','e','a','l') client (and therefore resolve to an enum), or
	//	whether it's one of the NPC or SP_misc_weapon_shooter
	//
	assert(c != (gclient_t *)0xcdcdcdcd);

	if (c == NULL)
	{
		return -1;
	}

	if (ent->s.number < MAX_CLIENTS)
	{	// regular client...
		return (c - level.clients);
	}
	else
	{	// this must be an NPC or weapon_shooter, so mark it as special...
		return -2;	// yeuch, but distinguishes it from a valid 0 index, or -1 for client==NULL
	}
}

static gclient_t *GetGClientPtr(intptr_t c)
{
	if (c == -1)
	{
		return NULL;
	}
	if (c == -2)
	{
		return (gclient_t *) -2;	// preserve this value so that I know to load in one of Mike's private NPC clients later
	}

	if (!DF3_SaveClientIndexValid(c, level.maxclients, 0))
	{
		G_Error("SG: invalid client pointer index %lld (valid 0..%d)",
			static_cast<long long>(c), level.maxclients - 1);
	}
	return (level.clients + c);
}
//
//
////////////////////////////////


/////////// gitem_t * //////////
//
//
static int GetGItemNum (gitem_t *pItem)
{
	assert(pItem != (gitem_t*) 0xcdcdcdcd);

	if (pItem == NULL)
	{
		return -1;
	}

	return pItem - bg_itemlist;
}

static gitem_t *GetGItemPtr(int iItem)
{
	if (iItem == -1)
	{
		return NULL;
	}

	if (!DF3_SavePtrIndexValid(iItem, bg_numItems))
	{
		G_Error("SG: invalid item pointer index %d (valid 0..%d)",
			iItem, bg_numItems - 1);
	}
	return &bg_itemlist[iItem];
}
//
//
////////////////////////////////


/////////// vehicleInfo_t * //////////
//
//
static int GetVehicleInfoNum(vehicleInfo_t *pVehicleInfo)
{
	assert(pVehicleInfo != (vehicleInfo_t*) 0xcdcdcdcd);

	if (pVehicleInfo == NULL)
	{
		return -1;
	}

	return pVehicleInfo - g_vehicleInfo;
}

static vehicleInfo_t *GetVehicleInfoPtr(int iVehicleIndex)
{
	if (iVehicleIndex == -1)
	{
		return NULL;
	}

	if (!DF3_SavePtrIndexValid(iVehicleIndex, numVehicles))
	{
		G_Error("SG: invalid vehicleInfo pointer index %d (valid 0..%d)",
			iVehicleIndex, numVehicles - 1);
	}
	return &g_vehicleInfo[iVehicleIndex];
}
//
//
////////////////////////////////


// Every field in these two switches is reached through a pointer into a
// structure being walked by byte offset, so its alignment is whatever that
// offset happens to give - not the alignment the type wants. Reading or writing
// through a cast is undefined even where the hardware shrugs, and
// UndefinedBehaviorSanitizer says so on the first map that autosaves:
//
//   g_savegame.cpp:498: store to misaligned address for type 'void *',
//   which requires 8 byte alignment
//
// That was the F_NULL case. The rest of the switch has the same shape and had
// simply not been reported yet, so all of it goes through these instead. A
// memcpy of the same size is the same operation without the promise the
// compiler is entitled to make about alignment; the generated code is a load
// and a store either way.
template<typename T> static inline T sg_load( const void *pv )
{
	T v;
	memcpy( &v, pv, sizeof( v ) );
	return v;
}

template<typename T> static inline void sg_store( void *pv, T v )
{
	memcpy( pv, &v, sizeof( v ) );
}

static void EnumerateField(const save_field_t *pField, const byte *pbBase)
{
	void *pv = (void *)(pbBase + pField->iOffset);

	switch (pField->eFieldType)
	{
	case F_STRING:
		sg_store<int>( pv, GetStringNum( sg_load<char *>( pv ) ) );
		break;

	case F_GENTITY:
		sg_store<intptr_t>( pv, GetGEntityNum( sg_load<gentity_t *>( pv ) ) );
		break;

	case F_GROUP:
		sg_store<int>( pv, GetGroupNumber( sg_load<AIGroupInfo_t *>( pv ) ) );
		break;

	case F_GCLIENT:
		sg_store<intptr_t>( pv, GetGClientNum( sg_load<gclient_t *>( pv ), (gentity_t *) pbBase ) );
		break;

	case F_ITEM:
		sg_store<int>( pv, GetGItemNum( sg_load<gitem_t *>( pv ) ) );
		break;

	case F_VEHINFO:
		sg_store<int>( pv, GetVehicleInfoNum( sg_load<vehicleInfo_t *>( pv ) ) );
		break;

	case F_BEHAVIORSET:
		{
			const char **p = (const char **) pv;
			for (int i=0; i<NUM_BSETS; i++)
			{
				pv = &p[i];	// since you can't ++ a void ptr
				sg_store<int>( pv, GetStringNum( sg_load<char *>( pv ) ) );
			}
		}
		break;

/*MCG
	case F_BODYQUEUE:
		{
			gentity_t **p = (gentity_t **) pv;
			for (int i=0; i<BODY_QUEUE_SIZE; i++)
			{
				pv = &p[i];	// since you can't ++ a void ptr
				*(int *)pv = GetGEntityNum(*(gentity_t **)pv);
			}
		}
		break;
*/

	case F_ALERTEVENT:	// convert all gentity_t ptrs in an alertEvent array into indexes...
		{
			alertEvent_t* p = (alertEvent_t *) pv;

			for (int i=0; i<MAX_ALERT_EVENTS; i++)
			{
				p[i].owner = (gentity_t *) GetGEntityNum(p[i].owner);
			}
		}
		break;

	case F_AIGROUPS:	// convert to ptrs within this into indexes...
		{
			AIGroupInfo_t* p = (AIGroupInfo_t *) pv;

			for (int i=0; i<MAX_FRAME_GROUPS; i++)
			{
				p[i].enemy		= (gentity_t *) GetGEntityNum(p[i].enemy);
				p[i].commander	= (gentity_t *) GetGEntityNum(p[i].commander);
			}
		}
		break;

	case F_ANIMFILESETS:
		{
			// LIM-15.  Only the first numKnownAnimFileSets entries go into
			// the file, so only those may be converted here.  Each non-NULL
			// stringData becomes a STRG chunk, and a converted tail entry
			// would emit a chunk the reader never asks for.  F_ANIMFILESETS
			// names exactly one field - level_locals_t::knownAnimFileSets -
			// so the count can be taken off the instance being enumerated.
			const level_locals_t* pLevel = (const level_locals_t *) pbBase;
			const int numSets = pLevel->numKnownAnimFileSets;

			animFileSet_t* p = (animFileSet_t *) pv;

			for ( int i = 0; i < numSets; i++ ) {
				const int torsoCount = p[i].torsoAnimEventCount;
				const int legsCount = p[i].legsAnimEventCount;
				for ( int j = 0; j < torsoCount; j++ ) {
					byteAlias_t *baTorso = (byteAlias_t *)&p[i].torsoAnimEvents[j].stringData;
					const char *ptAnimEventStringData = p[i].torsoAnimEvents[j].stringData;
					baTorso->i = GetStringNum( ptAnimEventStringData );
				}
				for ( int j = 0; j < legsCount; j++ ) {
					byteAlias_t *baLegs = (byteAlias_t *)&p[i].legsAnimEvents[j].stringData;
					const char *plAnimEventStringData = p[i].legsAnimEvents[j].stringData;
					baLegs->i = GetStringNum( plAnimEventStringData );
				}
			}
		}
		break;

	case F_BOOLPTR:
		DF3_SaveBoolPtrEncode( pv );
		break;

	// These are pointers that are always recreated
	case F_NULL:
		sg_store<void *>( pv, NULL );
		break;

	case F_IGNORE:
		break;

	default:
		G_Error ("EnumerateField: unknown field type");
		break;
	}
}

template<typename T>
static void EnumerateFields(
	const save_field_t* pFields,
	const T* src_instance,
	unsigned int ulChid)
{
	strList.clear();

	const byte* pbData = reinterpret_cast<const byte*>(
		src_instance);

	// enumerate all the fields...
	//
	if (pFields)
	{
		for (auto pField = pFields; pField->psName; ++pField)
		{
			assert(pField->iOffset < sizeof(T));
			::EnumerateField(pField, pbData);
		}
	}

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	// save out raw data...
	//
	saved_game.reset_buffer();

	src_instance->sg_export(
		saved_game);

	saved_game.write_chunk(
		ulChid);

	// save out any associated strings..
	//
	for (const auto& it : strList)
	{
		saved_game.write_chunk(
			INT_ID('S', 'T', 'R', 'G'),
			it.c_str(),
			static_cast<int>(it.length() + 1));
	}
}


static void EvaluateField(const save_field_t *pField, byte *pbBase, byte *pbOriginalRefData/* may be NULL*/)
{
	void *pv		 = (void *)(pbBase			  + pField->iOffset);
	void *pvOriginal = (void *)(pbOriginalRefData + pField->iOffset);

	switch (pField->eFieldType)
	{
	case F_STRING:
		sg_store<char *>( pv, GetStringPtr( sg_load<int>( pv ),
			pbOriginalRefData ? sg_load<char *>( pvOriginal ) : NULL ) );
		break;

	case F_GENTITY:
		sg_store<gentity_t *>( pv, GetGEntityPtr( sg_load<intptr_t>( pv ) ) );
		break;

	case F_GROUP:
		sg_store<AIGroupInfo_t *>( pv, GetGroupPtr( sg_load<int>( pv ) ) );
		break;

	case F_GCLIENT:
		sg_store<gclient_t *>( pv, GetGClientPtr( sg_load<intptr_t>( pv ) ) );
		break;

	case F_ITEM:
		sg_store<gitem_t *>( pv, GetGItemPtr( sg_load<int>( pv ) ) );
		break;

	case F_VEHINFO:
		sg_store<vehicleInfo_t *>( pv, GetVehicleInfoPtr( sg_load<int>( pv ) ) );
		break;

	case F_BEHAVIORSET:
		{
			byte *p  = static_cast<byte *>( pv );
			byte *pO = static_cast<byte *>( pvOriginal );
			for (int i=0; i<NUM_BSETS; i++, p += sizeof(char *), pO += sizeof(char *))
			{
				sg_store<char *>( p, GetStringPtr( sg_load<int>( p ),
					pbOriginalRefData ? sg_load<char *>( pO ) : NULL ) );
			}
		}
		break;

/*MCG
	case F_BODYQUEUE:
		{
			gentity_t **p = (gentity_t **) pv;
			for (int i=0; i<BODY_QUEUE_SIZE; i++, p++)
			{
				*p = GetGEntityPtr(*(int *)p);
			}
		}
		break;
*/

	case F_ALERTEVENT:
		{
			alertEvent_t* p = (alertEvent_t *) pv;

			for (int i=0; i<MAX_ALERT_EVENTS; i++)
			{
				p[i].owner = GetGEntityPtr((intptr_t)(p[i].owner));
			}
		}
		break;

	case F_AIGROUPS:	// convert to ptrs within this into indexes...
		{
			AIGroupInfo_t* p = (AIGroupInfo_t *) pv;

			for (int i=0; i<MAX_FRAME_GROUPS; i++)
			{
				p[i].enemy		= GetGEntityPtr((intptr_t)(p[i].enemy));
				p[i].commander	= GetGEntityPtr((intptr_t)(p[i].commander));
			}
		}
		break;

	case F_ANIMFILESETS:
		{
			// LIM-15, the reading half.  The count has already been read out
			// of the file into this instance, and only that many sets follow
			// it.  Converting a tail entry would read a STRG chunk that was
			// never written - the encoded value there is not an index but a
			// string length, so a stale pointer in the tail would demand a
			// chunk of its own and desynchronise the whole stream.
			const level_locals_t* pLevel = (const level_locals_t *) pbBase;
			const int numSets = pLevel->numKnownAnimFileSets;

			animFileSet_t* p = (animFileSet_t *) pv;
			char *pO;
			for (int i=0; i<numSets; i++)
			{
				const int torsoCount = p[i].torsoAnimEventCount;
				const int legsCount = p[i].legsAnimEventCount;
				for ( int j = 0; j < torsoCount; j++ )
				{
					pO = pbOriginalRefData ? level.knownAnimFileSets[i].torsoAnimEvents[j].stringData : NULL;
					p[i].torsoAnimEvents[j].stringData = GetStringPtr((intptr_t)p[i].torsoAnimEvents[j].stringData, pO);
				}
				for ( int j = 0; j < legsCount; j++ )
				{
					pO = pbOriginalRefData ? level.knownAnimFileSets[i].legsAnimEvents[j].stringData : NULL;
					p[i].legsAnimEvents[j].stringData = GetStringPtr((intptr_t)p[i].legsAnimEvents[j].stringData, pO);
				}
			}
		}
		break;
//	// These fields are patched in when their relevant owners are loaded
	case F_BOOLPTR:
	case F_NULL:
		break;

	case F_IGNORE:
		break;

	default:
		G_Error ("EvaluateField: unknown field type");
		break;
	}
}


// copy of function in sv_savegame
static const char *SG_GetChidText( unsigned int chid ) {
	static char	chidtext[5];

	byteAlias_t *ba = (byteAlias_t *)&chidtext;
	ba->ui = BigLong( chid );
	chidtext[4] = '\0';

	return chidtext;
}

template<typename T>
static void EvaluateFields(
	const save_field_t* pFields,
	T* pbData,
	byte* pbOriginalRefData,
	unsigned int ulChid)
{
	T& instance = *pbData;

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	if (ulChid != INT_ID('G', 'C', 'L', 'I'))
	{
		saved_game.read_chunk(
			ulChid,
			instance);
	}
	else
	{
		// A RETAIL SAVE IS REFUSED, LOUDLY (FND-15, AUD-06). A client chunk
		// of the wrong size used to be tried as the retail game's client and
		// copied across field by field - the one place where a retail save
		// was still quietly accepted, against the rule that it is not ours
		// to open, and the copy took its tail from the destination's offset
		// in the source, reading past the stack object.
		if (!saved_game.try_read_chunk(
			ulChid,
			instance))
		{
			::G_Error(
				::va("save game: client chunk '%s' is not this engine's client - "
					"saves from the retail game are not read\n",
					::SG_GetChidText(ulChid)));
		}
	}

	if (pFields)
	{
		for (const save_field_t* pField = pFields; pField->psName; ++pField)
		{
			::EvaluateField(
				pField,
				reinterpret_cast<byte*>(pbData),
				pbOriginalRefData);
		}
	}
}

/*
==============
WriteLevelLocals

All pointer variables (except function pointers) must be handled specially.
==============
*/
static void WriteLevelLocals ()
{
	level_locals_t *temp = (level_locals_t *)gi.Malloc(sizeof(level_locals_t), TAG_TEMP_WORKSPACE, qfalse);
	*temp = level;	// copy out all data into a temp space

	EnumerateFields(savefields_LevelLocals, temp, INT_ID('L','V','L','C'));
	gi.Free(temp);
}

/*
==============
ReadLevelLocals

All pointer variables (except function pointers) must be handled specially.
==============
*/
static void ReadLevelLocals ()
{
	// preserve client ptr either side of the load, because clients are already saved/loaded through Read/Writegame...
	//
	gclient_t *pClients = level.clients;	// save clients

	level_locals_t *temp = (level_locals_t *)gi.Malloc(sizeof(level_locals_t), TAG_TEMP_WORKSPACE, qfalse);
	*temp = level;	// struct copy
	EvaluateFields(savefields_LevelLocals, temp, (byte *)&level, INT_ID('L','V','L','C'));
	level = *temp;					// struct copy

	level.clients = pClients;				// restore clients
	gi.Free(temp);
}

// THE SABER STRINGS savefields_gClient LEAVES ALONE. It converts name and the
// sound dirs to string numbers; fullName, model, skin and the two broken-saber
// names it does not (they are commented out there, "stomped over by specific
// code elsewhere" on load), so they went into the file as what they are - the
// low half of a pointer, which is where this run's module and heap happened to
// be loaded. Nothing reads them back as anything but garbage, and two saves of
// the same world differed by them (DET-03, the replay measurement). The copy
// being saved gets NULL instead; the live client keeps its strings.
static void SG_ForgetSaberPointers( gclient_t &client )
{
	Game_SaveGameSanitizeClient( client );
}

static void WriteGEntities(qboolean qbAutosave)
{
	int iCount = 0;
	int i;

	for (i=0; i<(qbAutosave?1:globals.num_entities); i++)
	{
		gentity_t* ent = &g_entities[i];

		if ( ent->inuse )
		{
			iCount++;
		}
	}

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.write_chunk<int32_t>(
		INT_ID('N', 'M', 'E', 'D'),
		iCount);

	for (i=0; i<(qbAutosave?1:globals.num_entities); i++)
	{
		gentity_t* ent = &g_entities[i];

		if ( ent->inuse)
		{
			saved_game.write_chunk<int32_t>(
				INT_ID('E', 'D', 'N', 'M'),
				i);

			qboolean qbLinked = ent->linked;
			gi.unlinkentity( ent );
			gentity_t tempEnt = *ent;	// make local copy
			// Shallow copy shares ent->ghoul2's handle; ensure an exception mid-write
			// never frees the live entity's Ghoul2 slot from ~gentity_t() (BEN-109).
			df3::ScopeGuard tempEntGhoul2Guard( [&tempEnt]() {
				tempEnt.ghoul2.kill();
			} );
			tempEnt.linked = qbLinked;

			if (qbLinked)
			{
				gi.linkentity( ent );
			}

			EnumerateFields(savefields_gEntity, &tempEnt, INT_ID('G','E','N','T'));

			// now for any fiddly bits that would be rather awkward to build into the enumerator...
			//
			if (tempEnt.NPC)
			{
				gNPC_t npc = *ent->NPC;	// NOT *tempEnt.NPC; !! :-)

				EnumerateFields(savefields_gNPC, &npc, INT_ID('G','N','P','C'));
			}

			if (tempEnt.client == (gclient_t *)-2)	// I know, I know...
			{
				gclient_t client = *ent->client;	// NOT *tempEnt.client!!
				SG_ForgetSaberPointers( client );
				EnumerateFields(savefields_gClient, &client, INT_ID('G','C','L','I'));
			}

			if (tempEnt.parms)
			{
				saved_game.write_chunk(
					INT_ID('P', 'A', 'R', 'M'),
					*ent->parms);
			}

			if (tempEnt.m_pVehicle)
			{
				Vehicle_t vehicle = *ent->m_pVehicle;	// NOT *tempEnt.m_pVehicle!!
				EnumerateFields(savefields_gVHIC, &vehicle, INT_ID('V','H','I','C'));
			}

			// the scary ghoul2 saver stuff...  (fingers crossed)
			//
			gi.G2API_SaveGhoul2Models(tempEnt.ghoul2);
			tempEnt.ghoul2.kill(); // this handle was shallow copied from an ent. We don't want it destroyed
		}
	}

	//Write out all entity timers
	TIMER_Save();//WriteEntityTimers();

	if (!qbAutosave)
	{
		// Save out dfscript VM state.
		df3::script::SaveVmState( ::gi.saved_game );

		// this marker needs to be here, it lets me know if Icarus doesn't load everything back later,
		//	which has happened, and doesn't always show up onscreen until certain game situations.
		//	This saves time debugging, and makes things easier to track.
		//
		static int iBlah = 1234;

		saved_game.write_chunk<int32_t>(
			INT_ID('I', 'C', 'O', 'K'),
			iBlah);
	}
	if (!qbAutosave )//really shouldn't need to write these bits at all, just restore them from the ents...
	{
		WriteInUseBits();
	}
}

static void ReadGEntities(qboolean qbAutosave)
{
	int		iCount = 0;
	int		i;

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.read_chunk<int32_t>(
		INT_ID('N', 'M', 'E', 'D'),
		iCount);

	if ( iCount < 0 || iCount > MAX_GENTITIES )
	{
		G_Error( "SG: invalid NMED entity count %d (valid 0..%d)", iCount, MAX_GENTITIES );
	}

	int iPreviousEntRead = -1;
	for (i=0; i<iCount; i++)
	{
		int iEntIndex = 0;

		saved_game.read_chunk<int32_t>(
			INT_ID('E', 'D', 'N', 'M'),
			iEntIndex);

		// AN ENTITY NUMBER FROM THE FILE IS CHECKED (FND-13, AUD-06). The
		// writer walks the entities in order, so each number is greater than
		// the last and below MAX_GENTITIES. Nothing checked either: a number
		// out of range indexed g_entities past its end, and one that went
		// backwards sent the j != iEntIndex loop below off through memory.
		if ( iEntIndex <= iPreviousEntRead || iEntIndex >= MAX_GENTITIES )
		{
			G_Error( "save game: entity %d after entity %d (limit %d)\n", iEntIndex, iPreviousEntRead, MAX_GENTITIES );
		}

		if (iEntIndex >= globals.num_entities)
		{
			globals.num_entities = iEntIndex + 1;
		}

		if (iPreviousEntRead != iEntIndex-1)
		{
			for (int j=iPreviousEntRead+1; j!=iEntIndex; j++)
			{
				if ( g_entities[j].inuse )		// not actually necessary
				{
					G_FreeEntity(&g_entities[j]);
				}
			}
		}
		iPreviousEntRead = iEntIndex;

		// slightly naff syntax here, but makes a few ops clearer later...
		//
		gentity_t  entity;
		gentity_t* pEntOriginal	= &entity;
		gentity_t* pEnt			= &g_entities[iEntIndex];
		*pEntOriginal = *pEnt;	// struct copy, so we can refer to original

		pEntOriginal->ghoul2.kill();
		gi.unlinkentity(pEnt);
		Df3Game()->FreeEntity( pEnt );

		//
		// sneaky:  destroy the ghoul2 object within this struct before binary-loading over the top of it...
		//
		gi.G2API_LoadSaveCodeDestructGhoul2Info(pEnt->ghoul2);
		pEnt->ghoul2.kill();

		// BEN-109: EvaluateFields(GENT) overwrites *pEnt with raw save bytes
		// (including a stale Ghoul2 handle and sentinel pointers 1 / -2 for
		// NPC/parms/vehicle/client) before reading sub-chunks. If any sub-chunk
		// throws ERR_DROP before G2API_LoadGhoul2Models completes, clear the
		// partially loaded entity so SV_Shutdown -> ShutdownGame unwinds cleanly
		// without tripping CGhoul2Info_v::Free()'s IsValid(mItem) assert.
		bool entLoadCommitted = false;
		df3::ScopeGuard entLoadRollback( [pEnt, &entLoadCommitted]() {
			if ( !entLoadCommitted ) {
				pEnt->ghoul2.kill();
				pEnt->NPC = nullptr;
				pEnt->parms = nullptr;
				pEnt->m_pVehicle = nullptr;
				pEnt->client = nullptr;
				pEnt->inuse = qfalse;
			}
		} );

		EvaluateFields(savefields_gEntity, pEnt, (byte *)pEntOriginal, INT_ID('G','E','N','T'));
		pEnt->ghoul2.kill();

		// now for any fiddly bits...
		//
		if (pEnt->NPC)	// will be qtrue/qfalse
		{
			gNPC_t tempNPC;

			EvaluateFields(savefields_gNPC, &tempNPC,(byte *)pEntOriginal->NPC, INT_ID('G','N','P','C'));

			// so can we pinch the original's one or do we have to alloc a new one?...
			//
			if (pEntOriginal->NPC)
			{
				// pinch this G_Alloc handle...
				//
				pEnt->NPC = pEntOriginal->NPC;
			}
			else
			{
				// original didn't have one (hmmm...), so make a new one...
				//
				//assert(0);	// I want to know about this, though not in release
				pEnt->NPC = (gNPC_t *) G_Alloc(sizeof(*pEnt->NPC));
			}

			// copy over the one we've just loaded...
			//
			*pEnt->NPC = tempNPC;	// struct copy

			//FIXME: do we need to do these too?
			/*
			if ( pEnt->s.number )
			{//not player
				G_LoadAnimFileSet( *pEnt, *pEnt->NPC_type );
				G_SetSkin( *pEnt, *pEnt->NPC_type, NULL );//  it probably wasn't the default skin, do we need this at all?
			}
			*/
		}
		else if ( pEntOriginal->NPC && gi.bIsFromZone( pEntOriginal->NPC, TAG_G_ALLOC ) )
		{
			gi.Free( pEntOriginal->NPC );
		}

		if (pEnt->client == (gclient_t*) -2)	// one of Mike G's NPC clients?
		{
			if (iEntIndex < MAX_CLIENTS)
			{
				G_Error("SG: player entity %d cannot carry NPC client sentinel -2", iEntIndex);
			}
			gclient_t tempGClient;

			EvaluateFields(savefields_gClient, &tempGClient, (byte *)pEntOriginal->client, INT_ID('G','C','L','I'));

			// can we pinch the original's client handle or do we have to alloc a new one?...
			//
			if (pEntOriginal->client)
			{
				// pinch this G_Alloc handle...
				//
				pEnt->client = pEntOriginal->client;
			}
			else
			{
				// original didn't have one (hmmm...) so make a new one...
				//
				pEnt->client = (gclient_t *) G_Alloc(sizeof(*pEnt->client));
			}

			// copy over the one we've just loaded....
			//
			*pEnt->client = tempGClient;	// struct copy

			if ( pEnt->s.number )
			{//not player
				Game_SaveGamePostLoadNPCClient( pEnt );
			}
		}
		else if ( iEntIndex >= MAX_CLIENTS && pEntOriginal->client &&
			gi.bIsFromZone( pEntOriginal->client, TAG_G_ALLOC ) )
		{
			gi.Free( pEntOriginal->client );
		}

		// Some Icarus thing... (probably)
		//
		if (pEnt->parms)	// will be qtrue/qfalse
		{
			parms_t tempParms;

			saved_game.read_chunk(
				INT_ID('P', 'A', 'R', 'M'),
				tempParms);

			// so can we pinch the original's one or do we have to alloc a new one?...
			//
			if (pEntOriginal->parms)
			{
				// pinch this G_Alloc handle...
				//
				pEnt->parms = pEntOriginal->parms;
			}
			else
			{
				// original didn't have one, so make a new one...
				//
				pEnt->parms = (parms_t *) G_Alloc(sizeof(*pEnt->parms));
			}

			// copy over the one we've just loaded...
			//
			*pEnt->parms = tempParms;	// struct copy
		}
		else if ( pEntOriginal->parms && gi.bIsFromZone( pEntOriginal->parms, TAG_G_ALLOC ) )
		{
			gi.Free( pEntOriginal->parms );
		}

		if (pEnt->m_pVehicle)	// will be qtrue/qfalse
		{
			Vehicle_t tempVehicle;

			EvaluateFields(savefields_gVHIC, &tempVehicle,(byte *)pEntOriginal->m_pVehicle, INT_ID('V','H','I','C'));

			// so can we pinch the original's one or do we have to alloc a new one?...
			//
			if (pEntOriginal->m_pVehicle)
			{
				// pinch this G_Alloc handle...
				//
				pEnt->m_pVehicle = pEntOriginal->m_pVehicle;
			}
			else
			{
				// original didn't have one, so make a new one...
				//
				pEnt->m_pVehicle = (Vehicle_t *) gi.Malloc( sizeof(Vehicle_t), TAG_G_ALLOC, qfalse );
			}

			// copy over the one we've just loaded...
			//
			*pEnt->m_pVehicle = tempVehicle;	// struct copy
		}
		else if ( pEntOriginal->m_pVehicle && gi.bIsFromZone( pEntOriginal->m_pVehicle, TAG_G_ALLOC ) )
		{
			gi.Free( pEntOriginal->m_pVehicle );
		}

		// the scary ghoul2 stuff...  (fingers crossed)
		//
		{
			saved_game.read_chunk(
				INT_ID('G', 'H', 'L', '2'));

			gi.G2API_LoadGhoul2Models(pEnt->ghoul2, nullptr);
			entLoadCommitted = true;
		}

//		gi.unlinkentity (pEntOriginal);
//		ICARUS_FreeEnt( pEntOriginal );
//		*pEntOriginal = *pEnt;	// struct copy
//		qboolean qbLinked = pEntOriginal->linked;
//		pEntOriginal->linked = qfalse;
//		if (qbLinked)
//		{
//			gi.linkentity (pEntOriginal);
//		}

		// because the sytem stores sfx_t handles directly instead of the set, we have to reget the set's sfx_t...
		//
		if (pEnt->s.eType == ET_MOVER && pEnt->s.loopSound>0)
		{
			if ( VALIDSTRING( pEnt->soundSet ))
			{
				extern int BMS_MID;	// from g_mover
				pEnt->s.loopSound = CAS_GetBModelSound( pEnt->soundSet, BMS_MID );
				if (pEnt->s.loopSound == -1)
				{
					pEnt->s.loopSound = 0;
				}
			}
		}

		Game_SaveGamePostLoadEntity( pEnt );

		qboolean qbLinked = pEnt->linked;
		pEnt->linked = qfalse;
		if (qbLinked)
		{
			gi.linkentity (pEnt);
		}
	}

	//Read in all the entity timers
	TIMER_Load();//ReadEntityTimers();

	if (!qbAutosave)
	{
		// now zap any g_ents that were inuse when the level was loaded, but are no longer in use in the saved version
		//	that we've just loaded...
		//
		for (i=iPreviousEntRead+1; i<globals.num_entities; i++)
		{
			if ( g_entities[i].inuse )	// not actually necessary
			{
				G_FreeEntity(&g_entities[i]);
			}
		}

		//Load ICARUS information
		Df3Game()->ClearEntityList();

		if ( !df3::script::LoadVmState( ::gi.saved_game ) )
		{
			G_Error( "SG: failed to load dfscript VM state from saved game" );
		}

		// check that Icarus has loaded everything it saved out by having a marker chunk after it...
		//
		static int iBlah = 1234;

		saved_game.read_chunk<int32_t>(
			INT_ID('I', 'C', 'O', 'K'),
			iBlah);
	}
	if (!qbAutosave)
	{
		ReadInUseBits();//really shouldn't need to read these bits in at all, just restore them from the ents...
	}
}


void WriteLevel(qboolean qbAutosave)
{
	if (!qbAutosave) //-always save the client
	{
		// write out one client - us!
		//
		assert(level.maxclients == 1);	// I'll need to know if this changes, otherwise I'll need to change the way ReadGame works
		gclient_t client = level.clients[0];
		SG_ForgetSaberPointers( client );
		EnumerateFields(savefields_gClient, &client, INT_ID('G','C','L','I'));
		WriteLevelLocals();	// level_locals_t level
	}

	OBJ_SaveObjectiveData();
	FX_Write();

	/////////////
	WriteGEntities(qbAutosave);
	Df3Game()->VariableSave();
	G_LoadSave_WriteMiscData();

	extern void CG_WriteTheEvilCGHackStuff(void);
	CG_WriteTheEvilCGHackStuff();

	// (Do NOT put any write-code below this line)
	//
	// put out an end-marker so that the load code can check everything was read in...
	//
	static int iDONE = 1234;

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.write_chunk<int32_t>(
		INT_ID('D', 'O', 'N', 'E'),
		iDONE);
}

void ReadLevel(qboolean qbAutosave, qboolean qbLoadTransition)
{
	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	if ( qbLoadTransition || !qbAutosave )
	{
		// Always load the client unless it's an autosave. In a load transition,
		// client data and objectives come from session data (G_ReadSessionData),
		// so read GCLI into a local copy without passing &level.clients[0] as
		// pbOriginalRefData (which would free live strings owned by it), and
		// discard it while still restoring the destination map's level locals.
		assert(qbLoadTransition || level.maxclients == 1);

		gclient_t GClient;
		byte *pbRef = qbLoadTransition ? NULL : reinterpret_cast<byte *>(&level.clients[0]);
		EvaluateFields(savefields_gClient, &GClient, pbRef, INT_ID('G','C','L','I'));
		if ( !qbLoadTransition )
		{
			level.clients[0] = GClient;	// struct copy
		}
		ReadLevelLocals();	// level_locals_t level
	}

	if ( qbLoadTransition )
	{
		// Read & throw away objective info
		saved_game.read_chunk(
			INT_ID('O', 'B', 'J', 'T'));
	}
	else
	{
		OBJ_LoadObjectiveData();//loads mission objectives AND tactical info
	}

	FX_Read();

	/////////////

	ReadGEntities(qbAutosave);
	Df3Game()->VariableLoad();
	G_LoadSave_ReadMiscData();

	extern void CG_ReadTheEvilCGHackStuff(void);
	CG_ReadTheEvilCGHackStuff();

	// (Do NOT put any read-code below this line)
	//
	// check that the whole file content was loaded by specifically requesting an end-marker...
	//
	static int iDONE = 1234;

	saved_game.read_chunk<int32_t>(
		INT_ID('D', 'O', 'N', 'E'),
		iDONE);
}

extern int64_t killPlayerTimer;
qboolean GameAllowedToSaveHere(void)
{
	return (qboolean)(!in_camera&&!killPlayerTimer);
}

//////////////////// eof /////////////////////
