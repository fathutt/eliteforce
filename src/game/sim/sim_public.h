//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/g_public.h                                    $
// $Revision:: 83                                                             $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 9:43a                                                 $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Game module information visible to server

#ifndef __G_PUBLIC_H__
#define __G_PUBLIC_H__

#include "sim_legacy_types.h"

#define TIKI_FRAME_CMD_EVERY_FRAME  -1
#define TIKI_FRAME_CMD_EXIT         -2
#define TIKI_FRAME_CMD_ENTRY        -3
#define TIKI_FRAME_CMD_LAST_SPECIAL -4
#define TIKI_FRAME_CMD_END          -5
#define TIKI_FRAME_CMD_MAXFRAMERATE ( 1000 / 50 )

typedef struct
{
   int         morph_index;
   float       percent;
} dtikimorphtarget_t;

#define	GAME_API_VERSION	4

// Shared server-to-game configstring slot layout.
#define	CS_SOUNDTRACK			8
#define	CS_FOGINFO  			9
#define	CS_SKYINFO  			10
#define	CS_GAME_VERSION			11
#define	CS_LEVEL_START_TIME		12
#define	CS_TERRAININFO  		13
#define	CS_ENTITYFADEINFO		14
#define	CS_DEBUGINFO			15
#define	CS_MODELS				32
#define	CS_SOUNDS				(CS_MODELS+MAX_MODELS)
#define	CS_IMAGES				(CS_SOUNDS+MAX_SOUNDS)
#define	CS_LIGHTSTYLES			(CS_IMAGES+MAX_IMAGES)
#define	CS_PLAYERS				(CS_LIGHTSTYLES+MAX_LIGHTSTYLES)
#define	CS_ITEMS				(CS_PLAYERS+MAX_CLIENTS)
#define	CS_AMMO					(CS_ITEMS+MAX_ITEMS)
#define	CS_LOCATIONS			(CS_AMMO+MAX_AMMO)
#define	CS_NUM_ARENAS			(CS_LOCATIONS+MAX_LOCATIONS)
#define	CS_ARENA_INFO			(CS_NUM_ARENAS+1)
#define	CS_NUM_TEAMS			(CS_ARENA_INFO+MAX_ARENA_INFO)
#define	CS_TEAM_INFO			(CS_NUM_TEAMS+1)
#define	CS_ARCHETYPE			(CS_TEAM_INFO + MAX_TEAM_INFO)
#define	CS_FAILEDREASON			(CS_ARCHETYPE + MAX_ARCHETYPES)
#define CS_OBJECTIVE_NAME		(CS_FAILEDREASON+1)
#define	CS_BOTINFO				(CS_OBJECTIVE_NAME + MAX_OBJECTIVE_NAMES)
#define CS_GENERAL_STRINGS		(CS_BOTINFO + 2)
#define	CS_MAX					(CS_GENERAL_STRINGS + MAX_GENERAL_STRINGS)

#if (CS_MAX) > MAX_CONFIGSTRINGS
#error overflow: (CS_MAX) > MAX_CONFIGSTRINGS
#endif

// Shared model alias archive ABI (Alias_GetList).
#define MAX_ALIAS_NAME_LENGTH 32
#define MAX_REAL_NAME_LENGTH 128
#define MAX_ANIM_NAME_LENGTH 128
#define MAX_ALIASLIST_NAME_LENGTH MAX_QPATH

typedef struct AliasActorNode_s
	{
	int actor_number;
	int number_of_times_played;
	byte been_played_this_loop;
	int last_time_played;
	struct AliasActorNode_s *next;
	} AliasActorNode_t;

typedef struct AliasListNode_s
	{
	char alias_name[MAX_ALIAS_NAME_LENGTH];
	char real_name[MAX_REAL_NAME_LENGTH];
	char anim_name[MAX_ANIM_NAME_LENGTH];
	float weight;
	qboolean loop_anim;
	byte global_flag;
	byte stop_flag;
	float timeout;
	int maximum_use;
	int number_of_times_played;
	byte been_played_this_loop;
	int last_time_played;
	AliasActorNode_t *actor_list;
	struct AliasListNode_s *next;
	} AliasListNode_t;

typedef struct AliasList_s
	{
	char name[MAX_ALIASLIST_NAME_LENGTH];
	qboolean dirty;
	int num_in_list;
	AliasListNode_t **sorted_list;
	AliasListNode_t *data_list;
	} AliasList_t;

// Shared server-to-game entity/camera/inventory ABI constants.
#define CF_CAMERA_CUT_BIT              ( 1 << 7 )

typedef enum {
	ET_MODELANIM,
	ET_PLAYER,
	ET_ITEM,
	ET_GENERAL,
	ET_MISSILE,
	ET_MOVER,
	ET_BEAM,
	ET_MULTIBEAM,
	ET_SPRITE,
	ET_PORTAL,
	ET_EVENT_ONLY,
	ET_RAIN,
	ET_LEAF,
	ET_SPEAKER,
	ET_PUSH_TRIGGER,
	ET_TELEPORT_TRIGGER,
	ET_DECAL,
	ET_EMITTER,
	ET_ROPE,
	ET_EVENTS
} entityType_t;

#define ITEM_NAME_AMMO_LEFT       0
#define ITEM_NAME_AMMO_RIGHT      1
#define ITEM_NAME_WEAPON_LEFT     2
#define ITEM_NAME_WEAPON_RIGHT    3
#define ITEM_NAME_WEAPON_DUAL     4

#define	FRAMETIME   		( level.fixedframetime )

// entity->svFlags
// the server does not know how to interpret most of the values
// in entityStates (level eType), so the game must explicitly flag
// special server behaviors
#define	SVF_NOCLIENT			      (1<<0)	// don't send entity to clients, even if it has effects
#define  SVF_BOT					      (1<<1)
#define	SVF_BROADCAST			      (1<<2)	// send to all connected clients
#define	SVF_PORTAL				      (1<<3)	// merge a second pvs at origin2 into snapshots
#define	SVF_SENDPVS				      (1<<4)	// even though it doesn't have a sound or modelindex, still run it through the pvs
#define	SVF_USE_CURRENT_ORIGIN	   (1<<5)	// entity->currentOrigin instead of entity->s.origin
  									                  // for link position (missiles and movers)
#define	SVF_DEADMONSTER			   (1<<6)	// treat as CONTENTS_DEADMONSTER for collision
#define	SVF_MONSTER					   (1<<7)	// treat as CONTENTS_MONSTER for collision
#define	SVF_USEBBOX 				   (1<<9)	// do not perform perfect collision use the bbox instead
#define	SVF_ONLYPARENT				   (1<<10)	// only send this entity to its parent
#define	SVF_HIDEOWNER				   (1<<11)	// hide the owner of the client
#define	SVF_MONSTERCLIP            (1<<12)	// treat as CONTENTS_MONSTERCLIP for collision
#define	SVF_PLAYERCLIP             (1<<13)	// treat as CONTENTS_PLAYERCLIP for collision
#define  SVF_SENDONCE               (1<<14)  // Send this entity over the network at least one time
#define  SVF_SENT                   (1<<15)  // This flag is set when the entity has been sent over at least one time

typedef enum
	{
	SOLID_NOT,			// no interaction with other objects
	SOLID_TRIGGER,		// only touch when inside, after moving
	SOLID_BBOX,			// touch on edge
	SOLID_BSP			// bsp clip, touch on edge
	} solid_t;

//===============================================================

typedef struct gentity_s gentity_t;
typedef struct gclient_s gclient_t;

#ifndef GAME_INCLUDE

// the server needs to know enough information to handle collision and snapshot generation

struct gentity_s
   {
	entityState_t	         s;				      // communicated by server to clients
	struct hz_sim_playerState_s	   *client;
	qboolean	               inuse;
	qboolean	               linked;				// qfalse if not in any good cluster
	int			            linkcount;

	int			            svFlags;			   // SVF_NOCLIENT, SVF_BROADCAST, etc

	qboolean	               bmodel;				// if false, assume an explicit mins / maxs bounding box
									                  // only set by gi.SetBrushModel
	vec3_t		            mins, maxs;
	int			            contents;			// CONTENTS_TRIGGER, CONTENTS_SOLID, CONTENTS_BODY, etc
									                  // a non-solid entity should set to 0

	vec3_t		            absmin, absmax;	// derived from mins/maxs and origin + rotation

   float                   radius;           // radius of object
   vec3_t                  centroid;         // centroid, to be used with radius
   int                     areanum;          // areanum needs to be seen inside the game as well

	// currentOrigin will be used for all collision detection and world linking.
	// it will not necessarily be the same as the trajectory evaluation for the current
	// time, because each entity must be moved one at a time after time is advanced
	// to avoid simultanious collision issues
	vec3_t		            currentOrigin;
	vec3_t		            currentAngles;

	// when a trace call is made and passEntityNum != ENTITYNUM_NONE,
	// an ent will be excluded from testing if:
	// ent->s.number == passEntityNum	(don't interact with self)
	// ent->s.ownerNum = passEntityNum	(don't interact with your own missiles)
	// entity[ent->s.ownerNum].ownerNum = passEntityNum	(don't interact with other missiles from owner)
	int			            ownerNum;
	//gentity_t               *owner;		// objects never interact with their owners, to
									            // prevent player missiles from immediately
									            // colliding with their owner

   solid_t                 solid;
	// the game dll can add anything it wants after
	// this point in the structure
   };

#endif		// GAME_INCLUDE

//===============================================================

//
// functions provided by the main engine
//

// added for BOTLIB
//typedef struct bot_input_s bot_input_t;
//typedef struct bot_entitystate_s bot_entitystate_t;
//typedef struct client_s client_t;
//typedef struct usercmd_s usercmd_t;
// end BOTLIB additions

typedef struct
   {
	//============== general services ==================

	// print message on the local console
	void	         (*Printf)( const char *fmt, ... );
   void           (*DPrintf)( const char *fmt, ... );
	void	         (*WPrintf)( const char *fmt, ... );
   void           (*WDPrintf)( const char *fmt, ... );
   void           (*DebugPrintf)( const char *fmt, ... );

   void			  (*LocalizeFilePath)(const char* path, char* localizedPath);

	// abort the game
	void	         (*Error)( int errorLevel, const char *fmt, ... );

	// get current time for profiling reasons this should NOT be used for any game related tasks,
	// because it is not journaled
	int	         (*Milliseconds)( void );

	// managed memory allocation
	void	         *(*Malloc)( int size );
	void	         (*Free)( void *block );

	// console variable interaction
	cvar_t	      *(*cvar)( const char *var_name, const char *value, int flags );
	cvar_t		  *(*cvar_get)( const char *var_name);
	void           (*cvar_set)( const char *var_name, const char *value );
	// this section added for botlib compatibility
	void			(*Cvar_VariableStringBuffer)( const char *var_name, char *buffer, int bufsize );
	void			(*Cvar_Register)( vmCvar_t *vmCvar, const char *varName, const char *defaultValue, int flags );
	float			(*Cvar_VariableValue)( const char *var_name );
	void			(*Cvar_Update)( vmCvar_t *vmCvar );
	int				(*Cvar_VariableIntegerValue)( const char *var_name );
	// end cvar botlib additions

	// ClientCommand and ServerCommand parameter access
	int	         (*argc)( void );
	char	         *(*argv)( int n );
	const char	   *(*args)(void);
   void           (*AddCommand)( const char *cmd );

	// the returned buffer may be part of a larger pak file, or a discrete file from anywhere in the search path
	// a -1 return means the file does not exist NULL can be passed for buf to just determine existance
	int	         (*FS_ReadFile)( const char *name, void **buf, qboolean quiet );
	qboolean	 (*FS_Exists)( const char *filename );
	void	         (*FS_FreeFile)( void *buf );
	void	         (*FS_WriteFile)( const char *qpath, const void *buffer, int size );
   fileHandle_t   (*FS_FOpenFileWrite)( const char *qpath );
   fileHandle_t   (*FS_FOpenFileAppend)( const char *filename );
	char**        (*FS_ListFiles)( const char *path, const char *extension, int *numfiles );

   char *         (*FS_PrepFileWrite)( const char *filename );
   int	         (*FS_Write)( const void *buffer, int len, fileHandle_t f );
   int	         (*FS_Read)( void *buffer, int len, fileHandle_t f );
   void	         (*FS_FCloseFile)( fileHandle_t f );
   int		      (*FS_FTell)( fileHandle_t f );
   int		      (*FS_FSeek)( fileHandle_t f, long offset, int origin );
	//int				(*FS_filelength)( fileHandle_t f);
   void           (*FS_Flush)( fileHandle_t f );
	void				(*FS_DeleteFile)(const char *filename);
	int					(*FS_GetFileList)(  const char *path, const char *extension, char *listbuf, int bufsize ); // added for botlib
	
   const char *   (*GetArchiveFileName)( const char *gameName, const char *filename, const char *extension, qboolean tempFile );
	// add commands to the console as if they were typed in for map changing, etc
	void	         (*SendConsoleCommand)( const char *text );
	void	         (*DebugGraph)( float value, int color );

	//=========== server specific functionality =============

	// SendServerCommand reliably sends a command string to be interpreted by the given
	// client.  If ent is NULL, it will be sent to all clients
	void	         (*SendServerCommand)( int clientnum, const char *fmt, ... );
	
	int				(*GetNumFreeReliableServerCommands) ( int clientNum );

	// config strings hold all the index strings, the lightstyles, and misc data like the cdtrack.
	// All of the current configstrings are sent to clients when they connect, and
   // changes are sent to all connected clients.
   void           (*setConfigstring)( int index, const char *val );
   char *         (*getConfigstring)( int index );

   void           (*setUserinfo)( int index, const char *val );
   void           (*getUserinfo)( int index, char *buffer, int bufferSize );

	// sets mins and maxs based on the brushmodel name
	void	         (*SetBrushModel)( gentity_t *ent, const char *name );

	// collision detection
	void           (*trace)( trace_t *result, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int passEntityNum, int contentmask, qboolean cylinder );
	void           (*fulltrace)( trace_t *result, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int passEntityNum, int contentmask, qboolean cylinder );
	int		      (*pointcontents)( const vec3_t point, int passEntityNum );
	int		      (*pointbrushnum)( const vec3_t point, int passEntityNum );
	qboolean	      (*inPVS)( const vec3_t p1, const vec3_t p2 );
	qboolean	      (*inPVSIgnorePortals)( const vec3_t p1, const vec3_t p2 );
	void		      (*AdjustAreaPortalState)( gentity_t *ent, qboolean open );
	qboolean	      (*AreasConnected)( int area1, int area2 );

	int				(*GetLightingGroup)( const char *group_name );

	void				(*SetDynamicLight)( int dynamic_light, float intensity );
	void				(*SetDynamicLightDefault)( int dynamic_light, float intensity );

	void				(*SetWindDirection)( vec3_t direction );
	void				(*SetWindIntensity)( float wind_intensity );

	void				(*SetWeatherInfo)( weather_t type, int intensity );

	void				(*SetTimeScale)( float time_scale );
	// an entity will never be sent to a client or used for collision
	// if it is not passed to linkentity.  If the size, position, or
	// solidity changes, it must be relinked.
	void	         (*linkentity)( gentity_t *ent );
	void	         (*unlinkentity)( gentity_t *ent );		// call before removing an interactive entity

	// EntitiesInBox will perform exact checking to bmodels, as well as bounding box
	// intersection tests to other models
   int            (*AreaEntities)( const vec3_t mins, const vec3_t maxs, int *list, int maxcount, qboolean fullTrace );
	void				(*ClipToEntity)( trace_t *trace, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int entityNum, int contentmask );

	int			 (*objectivenameindex)( const char* name );
	int			 (*archetypeindex)(const char* name);
	int	         (*imageindex)( const char *name );
	int			 (*failedcondition)( const char *name );
	int	         (*itemindex)( const char *name );
	int	         (*soundindex)( const char *name );
	int	         (*modelindex)( const char *name );

  	void	         (*SetLightStyle)( int i, const char *data );

   const char	   *(*GameDir)( void );

   //
   // MODEL UTILITY FUNCTIONS
   //
   qboolean       (*IsModel)( int index );
	void		      (*setmodel)( gentity_t *ent, const char *name );
	void		      (*setviewmodel)( gentity_t *ent, const char *name );

   // DEF SPECIFIC STUFF
   int				(*NumAnims)( int modelindex );
   int				(*NumSkins)( int modelindex );
   int				(*NumSurfaces)( int modelindex );
   int				(*NumTags)( int modelindex );
	int				(*NumMorphs)( int modelindex );
   qboolean       (*InitCommands)( int modelindex, tiki_cmd_t * tiki_cmd );
   void				(*CalculateBounds)( int modelindex, float scale, vec3_t mins, vec3_t maxs );

   void				(*TIKI_CacheAnim)( const char * path );

   // ANIM SPECIFIC STUFF
   const char *   (*Anim_NameForNum)( int modelindex, int animnum );
   int				(*Anim_NumForName)( int modelindex, const char * name );
   int				(*Anim_Random)( int modelindex, const char * name );
   int				(*Anim_NumFrames)( int modelindex, int animnum );
   float				(*Anim_Time)( int modelindex, int animnum );
   void				(*Anim_Delta)( int modelindex, int animnum, vec3_t delta );
   void				(*Anim_AbsoluteDelta)( int modelindex, int animnum, vec3_t delta );
   int				(*Anim_Flags)( int modelindex, int animnum );
   qboolean			(*Anim_HasCommands) ( int modelindex, int animnum );

   // FRAME SPECIFIC STUFF
   qboolean       (*Frame_Commands)( int modelindex, int animnum, int framenum, tiki_cmd_t * tiki_cmd );
   void				(*Frame_Delta)( int modelindex, int animnum, int framenum, vec3_t delta );
   float				(*Frame_Time)( int modelindex, int animnum, int framenum );
   void				(*Frame_Bounds)( int modelindex, int animnum, int framenum, float scale, vec3_t mins, vec3_t maxs );

   // SURFACE SPECIFIC STUFF
   int				(*Surface_NameToNum)( int modelindex, const char * name );
   const char *   (*Surface_NumToName)( int modelindex, int num );
   int				(*Surface_Flags)( int modelindex, int num );
   int				(*Surface_NumSkins)( int modelindex, int num );

	// Morph specific stuff
	int				(*Morph_NumForName)( int modelindex, const char * name );
	const char *   (*Morph_NameForNum)( int modelindex, int num );

	dtikimorphtarget_t *(*GetExpression)( int modelindex, const char *expression_name, int *number_of_morph_targets );

   // TAG SPECIFIC STUFF
	int				(*Tag_NumForName)( int modelindex, const char * name );
   const char *   (*Tag_NameForNum)( int modelindex, int num );
   orientation_t  (*Tag_Orientation)( int modelindex, int anim, int frame, int num, float scale, int *bone_tag, vec4_t *bone_quat );
   orientation_t  (*Tag_OrientationEx)( int modelindex, int anim, int frame, int num, float scale, int *bone_tag, vec4_t *bone_quat,
      int crossblend_anim, int crossblend_frame, float crossblend_lerp, qboolean uselegs, qboolean usetorso, int torso_anim, int torso_frame,
      int torso_crossblend_anim, int torso_crossblend_frame, float torso_crossblend_lerp );
	int			   (*Bone_GetParentNum)( int modelindex, int bonenum );

   qboolean			(*Alias_Add)( int modelindex, const char * alias, const char * name, const char *parameters );
   const char *   (*Alias_FindRandom)( int modelindex, const char * alias );
   const char *   (*Alias_Find)( int modelindex, const char * alias );
   void				(*Alias_Dump)( int modelindex );
   void				(*Alias_Clear)( int modelindex );
	const char *   (*Alias_FindDialog)( int modelindex, const char * alias, int random, int entity_number );
	const char*    (*Alias_FindSpecificAnim)(int modelindex, const char *name );
	qboolean       (*Alias_CheckLoopAnim)(int modelindex, const char *name );
	void				*(*Alias_GetList)( int modelindex );
	void				(*Alias_UpdateDialog)( int model_index, const char *alias, int number_of_times_played, byte been_played_this_loop, int last_time_played );
	void				(*Alias_AddActorDialog)( int model_index, const char *alias, int actor_number, int number_of_times_played, byte been_played_this_loop, int last_time_played );

	const char *	(*NameForNum)( int modelindex );

   // GLOBAL ALIAS SYSTEM
   qboolean			(*GlobalAlias_Add)( const char * alias, const char * name, const char *parameters );
   const char *   (*GlobalAlias_FindRandom)( const char * alias );
   const char *   (*GlobalAlias_Find)( const char * alias );
   void				(*GlobalAlias_Dump)( void );
   void			   (*GlobalAlias_Clear)( void );

	qboolean			(*isClientActive)( const gentity_t *ent );

	void		      (*centerprintf)( const gentity_t *ent, CenterPrintImportance importance, const char *fmt, ...);
	void		      (*locationprintf)( const gentity_t *ent, int x, int y, const char *fmt, ...);

   // Sound
	void				(*Sound)( vec3_t *org, int entnum, int channel, const char *sound_name, float volume, float attenuation, float pitch_modifier, qboolean onlySendToSameEntity );
	void				(*StopSound)( int entnum, int channel );
 	float 		   (*SoundLength) ( const char *path );
	void				(*RecordHitMark)( int entnum, const vec3_t hitPos, const vec3_t hitDir, float damage, int meansOfDeath );
	char	         *(*GetNextMorphTarget)( const char *name, int *index, int *number_of_amplitudes, float *amplitude );

   unsigned short (*CalcCRC)(const unsigned char *start, int count);

   debugline_t		**DebugLines;
	int				*numDebugLines;

   void           (*LocateGameData)( gentity_t *gEnts, int numGEntities, int sizeofGEntity_t,
                                     playerState_t *clients, int sizeofGameClient );

   void           (*SetFarPlane)( int farplane, qboolean farplane_cull );
	void				(*TikiReload)( const char * modelstr );
	void				(*TikiLoadFromTS)( const char * path, const char * tikidata);
	void*				(*ToolServerGetData)( );
   void           (*SetSkyPortal)( qboolean skyportal );

	void				(*WidgetPrintf)( const char *widgetName, const char *fmt, ... );

	void				(*ProcessLoadingScreen)( const char *loadingStatus );

   // MISSION OBJECTIVE SPECIFIC STUFF
   
   const char*  (*MObjective_GetDescription)( const char* objectivename );
   void         (*MObjective_SetDescription)( const char* objectivename , const char* desc );

   qboolean     (*MObjective_GetShowObjective)( const char* objectivename );
   void         (*MObjective_SetShowObjective)( const char* objectivename , qboolean show );

   qboolean     (*MObjective_GetObjectiveComplete)( const char* objectivename );
   void         (*MObjective_SetObjectiveComplete)( const char* objectivename , qboolean complete );

   qboolean     (*MObjective_GetObjectiveFailed)( const char* objectivename );
   void         (*MObjective_SetObjectiveFailed)( const char* objectivename , qboolean failed );

   const char*  (*MObjective_GetNameFromIndex)( unsigned int index );
   int          (*MObjective_GetIndexFromName) (const char* name );
   void         (*MObjective_NewObjective)( const char* name );
   void         (*MObjective_ClearObjectiveList) (void);
   void         (*MObjective_ParseObjectiveFile) (const char* levelname );
   void			(*MObjective_Update)( const char* objectivesName );
	int			 (*MObjective_GetNumObjectives)(void);
	int			 (*MObjective_GetNumActiveObjectives)(void);
	int			 (*MObjective_GetNumCompleteObjectives)(void);
	int			 (*MObjective_GetNumFailedObjectives)(void);
	int			 (*MObjective_GetNumIncompleteObjectives)(void);

   // MISSION INFORMATION SPECIFIC STUFF
   const char*  (*MI_GetShader)( const char* informationname );
   void         (*MI_SetShader)( const char* informationname , const char* shader );

   const char*  (*MI_GetInformationData)( const char* informationname );
   void         (*MI_SetInformationData)( const char* informationname , const char* data );

   const char*  (*MI_GetNameFromIndex)( unsigned int index );
   int          (*MI_GetIndexFromName)( const char* name );
   void         (*MI_NewInformation)( const char* name );
   void         (*MI_ClearInformationList)( void );   

   void         (*MI_SetShowInformation) (const char* informationname , qboolean show );
   qboolean     (*MI_GetShowInformation) (const char* informationname );

	void		(*SR_InitializeStringResource)( void );
	void		(*SR_UninitializeStringResource)( void );
	void		(*SR_LoadLevelStrings)(const char* levelName);

	// View mode stuff
	unsigned int	(*GetViewModeMask)( const char *viewModeName );
	unsigned int	(*GetViewModeClassMask)( const char *className );
	qboolean			(*GetViewModeSendInMode)( unsigned int viewModeMask );
	qboolean			(*GetViewModeSendNotInMode)( unsigned int viewModeMask );
	qboolean			(*GetViewModeScreenBlend)( unsigned int viewModeMask, vec3_t color, float *alpha, qboolean *additive );

	void				(*GetLevelDefs)( const char *name, const char **environmentName, const char **levelName, const char **sublevelName );
	qboolean			(*areSublevels)( const char *oldMapName, const char *newMapName );

	const char *		(*SurfaceTypeToName)( unsigned int surfaceType );

	////////
	// Minimal engine utilities retained after BotLib removal (REF-02).
	int			(*PointContents)(vec3_t point);
	char		*(*BSPEntityData)(void);
	void		(*BSPModelMinsMaxsOrigin)(int modelnum, vec3_t angles, vec3_t mins, vec3_t maxs, vec3_t origin);
	int			(*AvailableMemory)(void);
	void		*(*HunkAlloc)(int size);
	int			(*FS_FOpenFile)( const char *qpath, fileHandle_t *file, fsMode_t mode );
	int			(*FS_Seek)( fileHandle_t f, long offset, int origin );
	void		(*DropClient)( int clientNum, const char *reason );
	void		(*SV_GetServerinfo)( char *buffer, int bufferSize );
	// DF3 Recast/Detour .dfnav path query (returns waypoint count <= maxPoints, 0 if unavailable).
	int (*Nav_FindPath)( const vec3_t start, const vec3_t end, vec3_t *outPoints, int maxPoints );
	// STITCH-01: Resolve stitched world section index (-1 if non-stitched or outside bounds).
	int (*GetStitchSectionForPoint)( const vec3_t point );
   } game_import_t;

//
// functions exported by the game subsystem
//
typedef struct {
	int			apiversion;

	// the init function will only be called when a game starts,
	// not each time a level is loaded.  Persistant data for clients
	// and the server can be allocated in init
	void		   (*Init) ( int startTime, int randomSeed);
	void		   (*Shutdown) (void);
	void		   (*Cleanup) ( qboolean restart );

	// each new level entered will cause a call to SpawnEntities
	void		   (*SpawnEntities) (const char *mapname, const char *entstring, int levelTime);
	void		   (*PostLoad)( void );
	void		   (*PostSublevelLoad)( const char *spawnPosName );

	// return NULL if the client is allowed to connect, otherwise return
	// a text string with the reason for denial
	const char *(*ClientConnect)( int clientNum, qboolean firstTime, qboolean isBot, qboolean checkPassword );

	void		   (*ClientBegin)( gentity_t *ent, const usercmd_t *cmd );
	void		   (*ClientUserinfoChanged)( gentity_t *ent, const char *userinfo );
	void		   (*ClientDisconnect)( gentity_t *ent );
	void		   (*ClientCommand)( gentity_t *ent );
	void		   (*ClientThink)( gentity_t *ent, usercmd_t *cmd );

   void		   (*PrepFrame)( void );
	void		   (*RunFrame)( int levelTime, int frameTime );
	qboolean		(*SendEntity)( gentity_t *clientEntity, gentity_t *entityToSend );
	void			(*UpdateEntityStateForClient)( gentity_t *clientEntity, entityState_t *state );
	void			(*UpdatePlayerStateForClient)( gentity_t *clientEntity, playerState_t *state );
	void			(*ExtraEntitiesToSend)( gentity_t *clientEntity, int *numExtraEntities, int *extraEntities );
	int			(*GetEntityCurrentAnimFrame)( int entityNum, int bodyPart );

	// ConsoleCommand will be called when a command has been issued
	// that is not recognized as a builtin function.
	// The game can issue gi.argc() / gi.argv() commands to get the command
	// and parameters.  Return qfalse if the game doesn't recognize it as a command.
	qboolean	   (*ConsoleCommand)( void );

   // Read/Write Persistant is for storing persistant cross level information
	// about the world state and the clients.
	// WriteGame is called every time a level is exited.
	// ReadGame is called every time a level is entered.
	void		   (*WritePersistant)( const char *filename, qboolean sublevelTransition );
	qboolean    (*ReadPersistant)( const char *filename, qboolean sublevelTransition );

 	// ReadLevel is called after the default map information has been
	// loaded with SpawnEntities, so any stored client spawn spots will
	// be used when the clients reconnect.
	void		   (*WriteLevel)( const char *filename, qboolean autosave );
	qboolean	   (*ReadLevel)( const char *filename );
	qboolean	   (*LevelArchiveValid)( const char *filename );

	qboolean	   (*inMultiplayerGame)( void );
	qboolean	   (*isDefined)(const char *propname);
	const char *   (*getDefine)(const char *propname);

	int		(*GetTotalGameFrames)(void);
	int		(*GetLevelTimeMs)(void);
	//
	// global variables shared between game and server
	//

	// The gentities array is allocated in the game dll so it
	// can vary in size from one game to another.
	//
	// The size will be fixed when ge->Init() is called
	// the server can't just use pointer arithmetic on gentities, because the
	// server's sizeof(struct gentity_s) doesn't equal gentitySize
	struct gentity_s	*gentities;
	int			      gentitySize;
	int			      num_entities;		// current number, <= max_entities
	int			      max_entities;

   const char        *error_message;
} game_export_t;

game_export_t *GetGameApi (game_import_t *import);

// =========================================================================
// ARCH-04: Pure C/POD server-to-sim bridge ABI (implemented in hz_sim_bridge.cpp).
// Keeps src/server/hz_server.cpp strictly isolated from internal sim/ headers.
// =========================================================================

#define HZ_SIM_PMF_LEVELEXIT        ( 1 << 12 )
#define HZ_SIM_PMF_ZOOM             ( 1 << 23 )
#define HZ_SIM_PMF_NIGHTVISION      ( 1 << 27 )

#define HZ_SIM_EF_CLOAK_ACTIVE      ( 1 << 16 )
#define HZ_SIM_EF_CLOAK_FLICKER     ( 1 << 17 )
#define HZ_SIM_EF_TACHYON_TAGGED    ( 1 << 18 )
#define HZ_SIM_EF_MAG_BOOTS_ACTIVE  ( 1 << 19 )
#define HZ_SIM_EF_SUIT_SHIELD       ( 1 << 20 )
#define HZ_SIM_EF_ACTOR_DOWNED      ( 1 << 21 )

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
	int active;
	float origin[3];
	float radius;
	int freqBand;
} HzSimBorgPulseOut;

typedef struct
{
	int actingPose;
	int emotionTag;
	float emotionWeight;
	unsigned int facialProfileFlags;
	int hasHandIk;
	int handIkSide;
	float handIkWorldPos[3];
	float handIkWorldNormal[3];
	float lcarsTapRateHz;
	int hasGazeOverride;
	float gazeWorldPos[3];
} HzSimActorActingOut;

typedef struct
{
	char name[16];
	int role;
	int healthPct;
	int shieldPct;
	int status;
} HzSimSquadMemberOut;

typedef struct
{
	float origin[3];
	float eyePos[3];
	float eyeFwd[3];
	float eyeRight[3];
	float eyeUp[3];
	float fov;
	int levelTimeMs;
	int adaptedWarnExpireMs;
	const char *weaponName;
} HzSimPlayerQueryIn;

typedef struct
{
	float weaponHeat;
	int weaponOverheated;
	int weaponOverheatState;
	float weaponVentProgress;
	float coolWinMin;
	float coolWinMax;
	int weaponMode;
	int weaponFreqBand;

	int zeroGMode;
	int inVacuum;
	float o2Pct;
	int helmetSealed;
	float magNormal[3];

	int deckAlertLevel;
	float sectorPressure;
	int crisisTelegraphKind;
	float crisisTelegraphSec;
	int holoDecoyActive;
	float holoDecoyPos[3];
	float holoDecoyYaw;
	float holoDecoyRemainingSec;
	int tacticalTurretActive;
	float tacticalTurretPos[3];
	float tacticalTurretYaw;
	int supplyCrateActive;
	float supplyCratePos[3];
	float thermalCoreCooldownSec;
	float replicatorBuffRemainingSec;

	int shieldAdaptedWarn;

	HzSimSquadMemberOut squadMembers[3];
	int squadStance;
	int downedBleedoutPct;
	int ctxMarkerValid;
	int ctxMarkerKind;
	float ctxMarkerPos[3];
	float ctxMarkerScreenX;
	float ctxMarkerScreenY;
	int focusProgressPct;
	float focusCooldownSec;
	char useableHint[96];

	int epsBudgetMW;
	int epsAlloc[4];
	int epsBlackout;

	int techData;
	int bioData;
	int tactData;
	unsigned int unlockedModulesMask;
	unsigned int equippedModulesMask;
	unsigned int perksMask;
	unsigned int squadPerksMask;

	int tachyonTargetsVisible;
	int enhancersPlaced;

	int dialogActive;
	char dialogSpeaker[64];
	char dialogPrompt[256];
	int dialogChoiceCount;
	char dialogChoices[4][128];

	int holoMode;
	int holoMalfunction;
	int missionFailed;
} HzSimPlayerTelemetryOut;

typedef struct
{
	float from[3];
	float to[3];
	int powered;
	int kind;
} HzSimEpsConduitOut;

typedef struct
{
	float pos[3];
	float fuseSec;
} HzSimThermalCoreOut;

typedef struct
{
	char name[64];
	char displayName[64];
	char icon[64];
	int ammo;
	int maxAmmo;
	int active;
	int available;
} HzSimWeaponSlotOut;

typedef struct
{
	char name[64];
	char icon[64];
	int count;
} HzSimInventorySlotOut;

typedef struct
{
	float origin[3];
	float radius;
} HzSimDmgPanelEventOut;

typedef struct
{
	int id;
	float origin[3];
	int stage;
	float pullRadius;
} HzSimHullBreachOut;

typedef struct
{
	float origin[3];
	float radius;
	float costMultiplier;
	int isBreach;
} HzSimNavHazardOut;

void HzSim_ResetWeaponOverheat( void );
int HzSim_HandleUseRisingEdge( const float eye[3], const float fwd[3], float nowSec );
void HzSim_PollBorgPulses( HzSimBorgPulseOut *outPulse, int *outAdaptedWarn );
int HzSim_HandleConsoleCommand( int argc, const char *const *argv, int levelTimeMs, int *outClearAdaptedWarn );
void HzSim_GetLevelFlags( int *outMissionFailed, int *outCinematic );
unsigned int HzSim_InferFacialProfileFlags( const char *modelPath );
int HzSim_GetActorActingState( int entNum, HzSimActorActingOut *out );
void HzSim_FillPlayerSimTelemetry( const HzSimPlayerQueryIn *in, HzSimPlayerTelemetryOut *out );
int HzSim_GetEpsConduits( HzSimEpsConduitOut *out, int maxCount );
int HzSim_GetThermalCores( HzSimThermalCoreOut *out, int maxCount );
void HzSim_GetPlayerInventory( const char *activeWeaponName,
							   HzSimWeaponSlotOut *outWeapons, int maxWeapons, int *outWeaponCount,
							   int *outActiveWeaponIndex, unsigned int *outWeaponsMask,
							   HzSimInventorySlotOut *outInv, int maxInv, int *outInvCount );
int HzSim_DrainDmgPanelEvents( HzSimDmgPanelEventOut *out, int maxCount );
int HzSim_GetHullBreaches( HzSimHullBreachOut *out, int maxCount );
int HzSim_GetNavHazards( HzSimNavHazardOut *out, int maxCount );

#ifdef __cplusplus
}
#endif

#endif // __G_PUBLIC_H__
