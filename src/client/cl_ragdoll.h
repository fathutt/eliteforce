// PHY-04: Client-side cosmetic JoltPhysics ragdoll lifecycle and G2API bridge.
// Strictly client-side visual simulation; never affects server sim, savegames, or replays.

#pragma once

#include "core/dfo_g2_types.h"

void CL_Ragdoll_SetMap( const char *mapname );
void CL_Ragdoll_Clear( void );
void CL_Ragdoll_Shutdown( void );

void CL_Ragdoll_Set( CGhoul2Info_v &ghoul2, CRagDollParams *parms );
bool CL_Ragdoll_Update( CGhoul2Info_v &ghoul2, int64_t currentTimeUs, CRagDollUpdateParams *params );
