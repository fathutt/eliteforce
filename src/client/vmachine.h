/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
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

// vmachine.h -- virtual machine header for client
#ifndef __VMACHINE_H__
#define __VMACHINE_H__

#include "../core/q_shared.h"

/*
==================================================================

functions exported to the main executable

==================================================================
*/

typedef enum {
	CG_INIT,
	CG_SHUTDOWN,
	CG_CONSOLE_COMMAND,
	CG_DRAW_ACTIVE_FRAME,
	CG_CROSSHAIR_PLAYER,
	CG_CAMERA_POS,
	CG_CAMERA_ANG,

	// The datapad, as data rather than as five pages of drawing.
	CG_GET_DATAPAD_STATE,

	CG_GET_LOADOUT,
	CG_SET_LOADOUT,

	// Dedicated HUD data channel separate from playerState_t::stats[] (UI-97).
	CG_GET_HUD_STATE,

	// Diegetic Starfleet PADD viewmodel state sync (UI-03):
	// arg0 = open (0/1), arg1 = focusZoom (0/1).
	CG_SET_DIEGETIC_PADD

} cgameExport_t;

/*
==============================================================

VIRTUAL MACHINE

==============================================================
*/
typedef struct vm_s {
	// NOTE: arm64 mac has a different calling convention for fixed parameters vs. variadic parameters.
	//       As the cgame entryPoints (vmMain) in jk2 and jka use fixed arg0 to arg7 we can't use "..." around here or we end up with undefined behavior.
	//       See: https://developer.apple.com/documentation/apple-silicon/addressing-architectural-differences-in-your-macos-code
	intptr_t	(*entryPoint)( int callNum, intptr_t arg0, intptr_t arg1, intptr_t arg2, intptr_t arg3, intptr_t arg4, intptr_t arg5, intptr_t arg6, intptr_t arg7 );
} vm_t;

extern vm_t cgvm;

intptr_t	VM_CallArray( int callnum, const intptr_t args[8] );
void		CL_ShutdownCGame( void );

namespace df3_vm_detail {
	inline intptr_t ToArg( intptr_t v ) { return v; }
	inline intptr_t ToArg( std::nullptr_t ) { return 0; }
	template <typename T>
	inline intptr_t ToArg( T *p ) { return reinterpret_cast<intptr_t>( p ); }
	template <typename T>
	inline intptr_t ToArg( const T *p ) { return reinterpret_cast<intptr_t>( p ); }
	template <typename T>
	inline intptr_t ToArg( T v ) { return static_cast<intptr_t>( v ); }
}

template <typename... Args>
inline intptr_t VM_Call( int callnum, Args... rest ) {
	static_assert( sizeof...( rest ) <= 8, "VM_Call accepts at most 8 arguments" );
	intptr_t args[8] = { df3_vm_detail::ToArg( rest )... };
	return VM_CallArray( callnum, args );
}

#endif //__VMACHINE_H__
