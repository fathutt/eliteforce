/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "ui/rml/rml_crawl_state.h"

#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

int main()
{
	using namespace df3::crawl;
	const Timing t{};
	const int64_t total = TotalDurationMs( t, true, true, true );
	CHECK( total == t.introMs + t.logoMs + t.crawlMs );

	// Verify strict phase order and ZERO overlap between Intro, Logo, and Crawl
	// across the entire timeline at 10 ms granularity (owner decision 24.09).
	Phase prevPhase = Phase::Intro;
	float prevLogoScale = 100.0f;
	float prevCrawlProg = -1.0f;
	bool sawIntro = false;
	bool sawLogo = false;
	bool sawCrawl = false;

	for ( int64_t ms = 0; ms <= total + 200; ms += 10 ) {
		const Sample s = Evaluate( ms, t, true, true, true );

		// Non-decreasing phase progression.
		CHECK( static_cast<int>( s.phase ) >= static_cast<int>( prevPhase ) );
		prevPhase = s.phase;

		// Strict non-overlap: logo and crawl NEVER visible at the same time.
		CHECK( !( s.logoOpacity > 0.0f && s.crawlOpacity > 0.0f ) );
		CHECK( !( s.introOpacity > 0.0f && s.logoOpacity > 0.0f ) );
		CHECK( !( s.introOpacity > 0.0f && s.crawlOpacity > 0.0f ) );

		if ( s.phase == Phase::Intro ) {
			sawIntro = true;
			CHECK( s.blackOpacity == 1.0f );
			CHECK( s.logoOpacity == 0.0f );
			CHECK( s.crawlOpacity == 0.0f );
		} else if ( s.phase == Phase::Logo ) {
			sawLogo = true;
			CHECK( s.blackOpacity == 0.0f );
			CHECK( s.logoScale <= prevLogoScale + 1e-6f );
			prevLogoScale = s.logoScale;
			CHECK( s.crawlOpacity == 0.0f );
		} else if ( s.phase == Phase::Crawl ) {
			sawCrawl = true;
			CHECK( s.blackOpacity == 0.0f );
			CHECK( s.logoOpacity == 0.0f );
			CHECK( s.crawlProgress >= prevCrawlProg - 1e-6f );
			prevCrawlProg = s.crawlProgress;
		}
	}

	CHECK( sawIntro && sawLogo && sawCrawl );

	// Boundary checks right before and right at logo -> crawl handoff.
	const Sample endLogo = Evaluate( t.introMs + t.logoMs - 1, t, true, true, true );
	CHECK( endLogo.phase == Phase::Logo );
	CHECK( endLogo.crawlOpacity == 0.0f );

	const Sample startCrawl = Evaluate( t.introMs + t.logoMs, t, true, true, true );
	CHECK( startCrawl.phase == Phase::Crawl );
	CHECK( startCrawl.logoOpacity == 0.0f );

	const Sample done = Evaluate( total, t, true, true, true );
	CHECK( done.phase == Phase::Done && done.finished );

	// Optional phases: crawl without intro or logo goes directly to Crawl.
	const Sample crawlOnly = Evaluate( 1000, t, false, false, true );
	CHECK( crawlOnly.phase == Phase::Crawl && crawlOnly.crawlOpacity > 0.0f );

	// Empty crawl immediately reports Done.
	const Sample empty = Evaluate( 0, t, false, false, false );
	CHECK( empty.phase == Phase::Done && empty.finished );

	if ( g_failures == 0 ) {
		std::printf( "crawl_state_test: PASS\n" );
		return 0;
	}
	std::fprintf( stderr, "crawl_state_test: %d failure(s)\n", g_failures );
	return 1;
}
