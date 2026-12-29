/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-03: Unit tests for fgame SafePtr C++20 zero-copy comparison & move semantics.

#include "_pch_cpp.h"
#include "class.h"

#include <cstdio>
#include <cstdlib>
#include <utility>

namespace {

int gFailures = 0;

void *TestMalloc( int size ) { return std::malloc( static_cast<size_t>( size ) ); }
void TestFree( void *ptr ) { std::free( ptr ); }

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

void TestSafePtrZeroCopyCompareAndMove() {
	gi.Malloc = TestMalloc;
	gi.Free   = TestFree;
	// Compile-time proof that operator==/!= take const SafePtr<T>& (zero linked-list
	// AddReference/RemoveReference traffic per comparison).
	using CmpPtrPtr = int (*)( const SafePtr<Class> &, const SafePtr<Class> & );
	using CmpPtrRaw = int (*)( const SafePtr<Class> &, Class * );
	using CmpRawPtr = int (*)( Class *, const SafePtr<Class> & );
	CmpPtrPtr eqPP = &operator==<Class>;
	CmpPtrPtr nePP = &operator!=<Class>;
	CmpPtrRaw eqPR = &operator==<Class>;
	CmpPtrRaw nePR = &operator!=<Class>;
	CmpRawPtr eqRP = &operator==<Class>;
	CmpRawPtr neRP = &operator!=<Class>;
	(void)eqPP; (void)nePP; (void)eqPR; (void)nePR; (void)eqRP; (void)neRP;

	Class *obj1 = new Class();
	Class *obj2 = new Class();

	SafePtr<Class> p1( obj1 );
	SafePtr<Class> p2( obj1 );
	SafePtr<Class> p3( obj2 );
	const SafePtr<Class> &cp1 = p1;

	Check( cp1 == p2, "const SafePtr compares equal to SafePtr pointing to same object" );
	Check( cp1 != p3, "SafePtr compares unequal to different object" );
	Check( cp1 == obj1 && obj1 == cp1, "SafePtr compares equal to raw pointer" );
	Check( cp1 != obj2 && obj2 != cp1, "SafePtr compares unequal to other raw pointer" );
	Check( cp1.Pointer() == obj1, "const Pointer() returns target" );

	// Move constructor transfers ownership and nulls moved-from handle.
	SafePtr<Class> moved( std::move( p2 ) );
	Check( moved == obj1, "move-constructed SafePtr holds target" );
	Check( p2.Pointer() == nullptr, "moved-from SafePtr is cleared" );

	// Move assignment transfers ownership and clears source cleanly.
	SafePtr<Class> dst( obj2 );
	dst = std::move( moved );
	Check( dst == obj1, "move-assigned SafePtr holds new target" );
	Check( moved.Pointer() == nullptr, "move-assigned source SafePtr is cleared" );

	// Destroying target Class nulls all live SafePtrs pointing to it.
	delete obj1;
	Check( p1.Pointer() == nullptr, "target delete clears first SafePtr" );
	Check( dst.Pointer() == nullptr, "target delete clears moved SafePtr" );
	Check( p3.Pointer() == obj2, "unrelated SafePtr stays intact" );

	delete obj2;
	Check( p3.Pointer() == nullptr, "second target delete clears SafePtr" );
}

} // namespace

int main() {
	TestSafePtrZeroCopyCompareAndMove();
	if ( gFailures > 0 ) {
		std::fprintf( stderr, "fgame_safeptr_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "fgame_safeptr_test: PASS\n" );
	return 0;
}
