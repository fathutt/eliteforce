/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RATL-02: verify pool_vs::alloc_low/full, stack_vs::push/pop/top, and
// bits_base::set_bit/clear_bit/mark_bit/operator[] fail loudly even under
// NDEBUG (Release builds) instead of silently corrupting memory.

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <stdexcept>
#include <string>

#ifdef _MSC_VER
static int Q_stricmp( const char *a, const char *b ) { return _stricmp( a, b ); }
#else
#include <strings.h>
static int Q_stricmp( const char *a, const char *b ) { return strcasecmp( a, b ); }
#endif
static void Q_strncpyz( char *d, const char *s, int n )
{
	if ( n < 1 ) { return; }
	int i = 0;
	for ( ; i < n - 1 && s[i]; ++i ) { d[i] = s[i]; }
	d[i] = '\0';
}

#include "../src/core/ratl/pool_vs.h"
#include "../src/core/ratl/stack_vs.h"

namespace
{
struct RatlBoundsTrip : std::runtime_error
{
	int index;
	int capacity;
	RatlBoundsTrip( const char *what, int idx, int cap )
		: std::runtime_error( what ), index( idx ), capacity( cap ) {}
};

[[noreturn]] void tripHandler( const char *what, int index, int capacity )
{
	throw RatlBoundsTrip( what, index, capacity );
}

int g_failures = 0;

void check( bool ok, const char *what )
{
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		g_failures++;
	}
}

template <typename Fn>
void checkTrips( Fn &&fn, const char *expectSubstr, const char *what )
{
	bool caught = false;
	std::string msg;
	try {
		fn();
	} catch ( const RatlBoundsTrip &e ) {
		caught = true;
		msg = e.what();
	}
	check( caught && msg.find( expectSubstr ) != std::string::npos, what );
}
} // namespace

int main()
{
#ifndef NDEBUG
	std::printf( "FAIL: ratl_bounds_test must be built with NDEBUG\n" );
	return 1;
#endif

	ratl::bounds_fail_handler() = &tripHandler;

	// 1. pool_vs overflow
	{
		ratl::pool_vs<int, 4> pool;
		for ( int i = 0; i < 4; ++i ) {
			int idx = pool.alloc( i * 10 );
			check( idx >= 0 && idx < 4, "pool_vs valid alloc" );
		}
		check( pool.full(), "pool_vs reports full() at capacity" );
		checkTrips( [&]() { (void)pool.alloc( 99 ); }, "pool_vs::alloc_low",
			"pool_vs::alloc fails loudly when full under NDEBUG" );
		check( pool.size() == 4 && pool.full(), "pool_vs size stays clamped after refused alloc" );
	}

	// 2. stack_vs push/pop/top bounds
	{
		ratl::stack_vs<int, 3> st;
		checkTrips( [&]() { st.pop(); }, "stack_vs::pop", "stack_vs::pop fails loudly when empty" );
		checkTrips( [&]() { (void)st.top(); }, "stack_vs::top", "stack_vs::top fails loudly when empty" );

		st.push( 1 );
		st.push( 2 );
		st.push() = 3;
		check( st.full() && st.size() == 3, "stack_vs fills cleanly to capacity" );
		checkTrips( [&]() { st.push( 4 ); }, "stack_vs::push",
			"stack_vs::push(v) fails loudly when full under NDEBUG" );
		checkTrips( [&]() { (void)st.push(); }, "stack_vs::push",
			"stack_vs::push() fails loudly when full under NDEBUG" );
		checkTrips( [&]() { (void)st.push_raw(); }, "stack_vs::push_raw",
			"stack_vs::push_raw() fails loudly when full under NDEBUG" );
	}

	// 3. bits_base set_bit / clear_bit / mark_bit / operator[] bounds
	{
		ratl::bits_base<32> bits;
		bits.set_bit( 0 );
		bits.set_bit( 31 ); // bit 31 must not shift signed 1 << 31
		check( bits[0] && bits[31] && !bits[15], "bits_base valid range 0..31 works cleanly" );
		bits.clear_bit( 31 );
		check( !bits[31], "bits_base::clear_bit(31) works cleanly" );

		checkTrips( [&]() { bits.set_bit( -1 ); }, "bits_base::set_bit",
			"bits_base::set_bit(-1) fails loudly under NDEBUG" );
		checkTrips( [&]() { bits.set_bit( 32 ); }, "bits_base::set_bit",
			"bits_base::set_bit(32) fails loudly under NDEBUG" );
		checkTrips( [&]() { bits.clear_bit( -1 ); }, "bits_base::clear_bit",
			"bits_base::clear_bit(-1) fails loudly under NDEBUG" );
		checkTrips( [&]() { bits.clear_bit( 32 ); }, "bits_base::clear_bit",
			"bits_base::clear_bit(32) fails loudly under NDEBUG" );
		checkTrips( [&]() { bits.mark_bit( 32, true ); }, "bits_base::mark_bit",
			"bits_base::mark_bit(32) fails loudly under NDEBUG" );
		checkTrips( [&]() { (void)bits[32]; }, "bits_base::operator[]",
			"bits_base::operator[](32) fails loudly under NDEBUG" );
	}

	ratl::bounds_fail_handler() = nullptr;

	if ( g_failures ) {
		std::printf( "ratl_bounds_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "ratl_bounds_test: ok\n" );
	return 0;
}
