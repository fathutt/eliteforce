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

// vmachine.h -- direct in-process cgame dispatch wrapper
#ifndef __VMACHINE_H__
#define __VMACHINE_H__

#include <cstddef>
#include <utility>

#include "../core/q_shared.h"
#include "engine/api/cg_public.h"

typedef struct vm_s {
	// Fixed-arity signature avoids arm64 fixed-vs-variadic ABI mismatch.
	intptr_t	(*entryPoint)( int callNum, intptr_t arg0, intptr_t arg1, intptr_t arg2, intptr_t arg3, intptr_t arg4, intptr_t arg5, intptr_t arg6, intptr_t arg7 );
} vm_t;

extern vm_t cgvm;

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

	template <size_t... Is, typename... Args>
	inline intptr_t DispatchDirect( int callnum, std::index_sequence<Is...>, Args... args ) {
		if ( !cgvm.entryPoint ) {
			return -1;
		}
		return cgvm.entryPoint( callnum, ToArg( args )..., ( (void)Is, intptr_t{ 0 } )... );
	}
}

template <typename... Args>
inline intptr_t VM_Call( int callnum, Args... rest ) {
	static_assert( sizeof...( rest ) <= 8, "VM_Call accepts at most 8 arguments" );
	return df3_vm_detail::DispatchDirect(
		callnum, std::make_index_sequence<8 - sizeof...( rest )>{}, rest... );
}

#endif //__VMACHINE_H__
