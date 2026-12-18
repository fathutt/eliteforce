/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_SCRIPT_INTERNAL_H
#define DF3_SCRIPT_INTERNAL_H

#include "sim/g_local.h"
#include "sim/df3_script_iface.h"
#include "sim/df3_script_helpers.h"

extern stringID_table_t BSTable[];
extern stringID_table_t BSETTable[];
extern stringID_table_t WPTable[];
extern stringID_table_t teamTable[];
extern stringID_table_t DMSTable[];
extern stringID_table_t setTable[];

extern vec4_t textcolor_caption;
extern vec4_t textcolor_center;
extern vec4_t textcolor_scroll;
extern qboolean player_locked;

extern void DF3_TaskIDSet( gentity_t *ent, taskID_t taskType, int taskID );
extern void DF3_SetCinematicSkipScript( const char *script );
extern void DF3_CameraGroup( int entID, char *data );
extern void DF3_CameraGroupZOfs( float data );

extern char *DF3_GetAnimLower( gentity_t *ent );
extern char *DF3_GetAnimUpper( gentity_t *ent );
extern char *DF3_GetAnimBoth( gentity_t *ent );

#endif // DF3_SCRIPT_INTERNAL_H
