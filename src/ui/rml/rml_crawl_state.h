/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// Pure-C++ opening crawl phase state machine (UI-84).
//
// Sequence (owner decision 03.09 & 24.09):
//   1. Intro: "A long time ago..." on opaque black (#000000).
//   2. Logo:  black lifts to reveal the CIN_holdFirst starfield frame while the
//             MSDF vector title emblem recedes exponentially into space.
//   3. Crawl: strictly AFTER Logo finishes (zero overlap), localized MSDF text
//             scrolls up in 3D perspective over the held starfield.
//   4. Done:  opening crawl ends and hands off to the intro cutscene / map.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3 {
namespace crawl {

enum class Phase : uint8_t {
	Inactive = 0,
	Intro,
	Logo,
	Crawl,
	Done,
};

struct Timing {
	int64_t	introMs        = 4500;
	int64_t	introFadeMs    = 700;
	int64_t	logoMs         = 5500;
	int64_t	logoFadeOutMs  = 1100;
	float	logoStartScale = 1.85f;
	float	logoEndScale   = 0.05f;
	int64_t	crawlMs        = 38000;
	int64_t	crawlFadeInMs  = 800;
	int64_t	crawlFadeOutMs = 6000;
};

struct Sample {
	Phase	phase         = Phase::Inactive;
	float	blackOpacity  = 0.0f;
	float	introOpacity  = 0.0f;
	float	logoOpacity   = 0.0f;
	float	logoScale     = 1.0f;
	float	crawlOpacity  = 0.0f;
	float	crawlProgress = 0.0f;
	bool	finished      = false;
};

inline float Clamp01( float v ) noexcept
{
	return std::clamp( v, 0.0f, 1.0f );
}

inline int64_t TotalDurationMs( const Timing &t, bool hasIntro, bool hasLogo, bool hasCrawl ) noexcept
{
	int64_t total = 0;
	if ( hasIntro && t.introMs > 0 ) {
		total += t.introMs;
	}
	if ( hasLogo && t.logoMs > 0 ) {
		total += t.logoMs;
	}
	if ( hasCrawl && t.crawlMs > 0 ) {
		total += t.crawlMs;
	}
	return total;
}

inline Sample Evaluate( int64_t elapsedMs, const Timing &t,
	bool hasIntro, bool hasLogo, bool hasCrawl ) noexcept
{
	Sample out{};

	const int64_t introDur = ( hasIntro && t.introMs > 0 ) ? t.introMs : 0;
	const int64_t logoDur  = ( hasLogo  && t.logoMs  > 0 ) ? t.logoMs  : 0;
	const int64_t crawlDur = ( hasCrawl && t.crawlMs > 0 ) ? t.crawlMs : 0;
	const int64_t totalDur = introDur + logoDur + crawlDur;

	if ( totalDur <= 0 ) {
		out.phase = Phase::Done;
		out.finished = true;
		return out;
	}

	if ( elapsedMs < 0 ) {
		elapsedMs = 0;
	}

	if ( elapsedMs >= totalDur ) {
		out.phase = Phase::Done;
		out.crawlProgress = 1.0f;
		out.finished = true;
		return out;
	}

	// Phase 1: Intro text on solid black.
	if ( elapsedMs < introDur ) {
		out.phase = Phase::Intro;
		out.blackOpacity = 1.0f;
		const int64_t fade = std::min( t.introFadeMs, introDur / 2 );
		if ( fade > 0 && elapsedMs < fade ) {
			out.introOpacity = Clamp01( (float)elapsedMs / (float)fade );
		} else if ( fade > 0 && elapsedMs > introDur - fade ) {
			out.introOpacity = Clamp01( (float)( introDur - elapsedMs ) / (float)fade );
		} else {
			out.introOpacity = 1.0f;
		}
		return out;
	}

	const int64_t afterIntro = elapsedMs - introDur;

	// Phase 2: Receding vector MSDF logo over held starfield (zero overlap with crawl).
	if ( afterIntro < logoDur ) {
		out.phase = Phase::Logo;
		out.blackOpacity = 0.0f;
		const float u = Clamp01( (float)afterIntro / (float)logoDur );
		const float s0 = std::max( t.logoStartScale, 0.01f );
		const float s1 = std::clamp( t.logoEndScale, 0.005f, s0 );
		// Exponential recede matches constant perspective recession velocity.
		out.logoScale = s0 * std::pow( s1 / s0, u );

		const int64_t fadeOut = std::min( t.logoFadeOutMs, logoDur );
		if ( fadeOut > 0 && afterIntro > logoDur - fadeOut ) {
			out.logoOpacity = Clamp01( (float)( logoDur - afterIntro ) / (float)fadeOut );
		} else {
			out.logoOpacity = 1.0f;
		}
		return out;
	}

	const int64_t afterLogo = afterIntro - logoDur;

	// Phase 3: Scrolling perspective MSDF crawl text (starts strictly after Logo finishes).
	out.phase = Phase::Crawl;
	out.blackOpacity = 0.0f;
	out.crawlProgress = Clamp01( (float)afterLogo / (float)crawlDur );

	const int64_t fadeIn = std::min( t.crawlFadeInMs, crawlDur / 4 );
	const int64_t fadeOut = std::min( t.crawlFadeOutMs, crawlDur / 2 );
	if ( fadeIn > 0 && afterLogo < fadeIn ) {
		out.crawlOpacity = Clamp01( (float)afterLogo / (float)fadeIn );
	} else if ( fadeOut > 0 && afterLogo > crawlDur - fadeOut ) {
		out.crawlOpacity = Clamp01( (float)( crawlDur - afterLogo ) / (float)fadeOut );
	} else {
		out.crawlOpacity = 1.0f;
	}

	return out;
}

} // namespace crawl
} // namespace df3
