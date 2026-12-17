/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// MIG-04: Client-side ring-buffer for saber slash trails and wall-mark
// contact tracking. Replaces the per-2ms `new CTrail` heap allocations and
// removes render-only trail state from playerState_t / saved games.

#ifndef DF3_CG_SABER_TRAIL_H
#define DF3_CG_SABER_TRAIL_H

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace df3 {

struct SaberTrailSample {
	float base[3] = { 0.0f, 0.0f, 0.0f };
	float tip[3] = { 0.0f, 0.0f, 0.0f };
	int64_t timeUs = 0;
	float durationMs = 40.0f;
	float rgb[3] = { 255.0f, 255.0f, 255.0f };
	int shaderHandle = 0;
	bool active = false;
};

struct SaberTrailQuad {
	float newBase[3];
	float newTip[3];
	float oldTip[3];
	float oldBase[3];
	float sNew;
	float sOld;
	float rgb[3];
	float alpha;
	int shaderHandle;
};

class SaberTrailRing {
public:
	static constexpr int kCapacity = 24;
	static constexpr int64_t kMinCadenceUs = 2000;   // 2 ms
	static constexpr int64_t kStaleGapUs = 300000;   // 300 ms
	static constexpr int64_t kMaxSpanUs = 80000;     // 80 ms (SABER_TRAIL_TIME * 2)

	// Wall-mark contact tracking (purely client-side visual state).
	bool haveOldPos[2] = { false, false };
	float oldPos[2][3] = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
	float oldNormal[2][3] = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };

	void Reset() {
		m_head = 0;
		m_count = 0;
		m_lastSampleUs = 0;
		m_hasAnchor = false;
		haveOldPos[0] = false;
		haveOldPos[1] = false;
		for ( int i = 0; i < 2; ++i ) {
			for ( int c = 0; c < 3; ++c ) {
				oldPos[i][c] = 0.0f;
				oldNormal[i][c] = 0.0f;
			}
		}
		for ( int i = 0; i < kCapacity; ++i ) {
			m_samples[i] = SaberTrailSample{};
		}
	}

	void ResetRibbon() {
		m_head = 0;
		m_count = 0;
		m_hasAnchor = false;
	}

	int Count() const { return m_count; }
	int64_t LastSampleUs() const { return m_lastSampleUs; }

	// Records the blade pose when inAction is true (enforcing >= 2 ms cadence).
	// When inAction is false, only updates anchor timing so resuming starts clean.
	void RecordPose( int64_t nowUs, bool inAction, const float base[3], const float tip[3],
		float durationMs, const float rgb[3], int shaderHandle )
	{
		if ( m_lastSampleUs > nowUs ) {
			// Pause / clock rewind: clamp and drop stale samples.
			m_lastSampleUs = nowUs;
			ResetRibbon();
		}

		PruneExpired( nowUs );

		if ( !inAction ) {
			return;
		}

		if ( m_hasAnchor && ( nowUs - m_lastSampleUs ) < kMinCadenceUs ) {
			return;
		}

		if ( m_hasAnchor && ( nowUs - m_lastSampleUs ) >= kStaleGapUs ) {
			ResetRibbon();
		}

		SaberTrailSample s;
		for ( int c = 0; c < 3; ++c ) {
			s.base[c] = base[c];
			s.tip[c] = tip[c];
			s.rgb[c] = rgb[c];
		}
		s.timeUs = nowUs;
		s.durationMs = ( durationMs > 1.0f ) ? durationMs : 1.0f;
		s.shaderHandle = shaderHandle;
		s.active = true;

		m_samples[m_head] = s;
		m_head = ( m_head + 1 ) % kCapacity;
		if ( m_count < kCapacity ) {
			++m_count;
		}
		m_lastSampleUs = nowUs;
		m_hasAnchor = true;
	}

	void PruneExpired( int64_t nowUs ) {
		while ( m_count > 0 ) {
			const int oldestIdx = ( m_head - m_count + kCapacity ) % kCapacity;
			const SaberTrailSample &oldest = m_samples[oldestIdx];
			const int64_t maxAgeUs = static_cast<int64_t>( oldest.durationMs * 1000.0f );
			if ( !oldest.active || nowUs < oldest.timeUs || ( nowUs - oldest.timeUs ) >= maxAgeUs ) {
				m_samples[oldestIdx].active = false;
				--m_count;
			} else {
				break;
			}
		}
		if ( m_count == 0 ) {
			m_hasAnchor = false;
		}
	}

	// Iterates contiguous live sample pairs oldest -> newest and invokes fn(const SaberTrailQuad&).
	template <typename Fn>
	int EmitQuads( int64_t nowUs, Fn &&fn ) const {
		if ( m_count < 2 ) {
			return 0;
		}
		int emitted = 0;
		const int oldestBase = ( m_head - m_count + kCapacity ) % kCapacity;
		for ( int i = 0; i < m_count - 1; ++i ) {
			const SaberTrailSample &oldS = m_samples[( oldestBase + i ) % kCapacity];
			const SaberTrailSample &newS = m_samples[( oldestBase + i + 1 ) % kCapacity];
			if ( !oldS.active || !newS.active ) {
				continue;
			}
			if ( oldS.shaderHandle != newS.shaderHandle || newS.shaderHandle == 0 ) {
				continue;
			}
			const int64_t spanUs = newS.timeUs - oldS.timeUs;
			if ( spanUs <= 0 || spanUs > kMaxSpanUs ) {
				continue;
			}

			const float durMs = ( newS.durationMs > 1.0f ) ? newS.durationMs : 1.0f;
			const float ageNewMs = static_cast<float>( nowUs - newS.timeUs ) * 0.001f;
			const float ageOldMs = static_cast<float>( nowUs - oldS.timeUs ) * 0.001f;
			if ( ageNewMs < 0.0f || ageNewMs >= durMs ) {
				continue;
			}

			const float fracNew = std::clamp( ageNewMs / durMs, 0.0f, 0.99f );
			const float fracOld = std::clamp( ageOldMs / durMs, 0.0f, 0.99f );

			SaberTrailQuad q{};
			for ( int c = 0; c < 3; ++c ) {
				q.newBase[c] = newS.base[c];
				q.newTip[c] = newS.tip[c];
				q.oldTip[c] = oldS.tip[c];
				q.oldBase[c] = oldS.base[c];
				q.rgb[c] = newS.rgb[c];
			}
			q.sNew = fracNew;
			q.sOld = fracOld;
			q.alpha = std::clamp( 1.0f - fracNew, 0.0f, 1.0f ) * 255.0f;
			q.shaderHandle = newS.shaderHandle;
			fn( q );
			++emitted;
		}
		return emitted;
	}

private:
	SaberTrailSample m_samples[kCapacity]{};
	int m_head = 0;
	int m_count = 0;
	int64_t m_lastSampleUs = 0;
	bool m_hasAnchor = false;
};

// Fixed-capacity client-side registry mapping (entityNum, saberNum, bladeNum) -> SaberTrailRing.
class SaberTrailStore {
public:
	static constexpr int kMaxSlots = 64;

	void Clear() {
		m_stamp = 0;
		for ( int i = 0; i < kMaxSlots; ++i ) {
			m_slots[i].used = false;
			m_slots[i].entityNum = -1;
			m_slots[i].saberNum = 0;
			m_slots[i].bladeNum = 0;
			m_slots[i].lastUsedStamp = 0;
			m_slots[i].ring.Reset();
		}
	}

	SaberTrailRing &Get( int entityNum, int saberNum, int bladeNum ) {
		++m_stamp;
		int freeIdx = -1;
		int lruIdx = 0;
		uint64_t lruStamp = ~0ULL;

		for ( int i = 0; i < kMaxSlots; ++i ) {
			Slot &s = m_slots[i];
			if ( s.used && s.entityNum == entityNum && s.saberNum == saberNum && s.bladeNum == bladeNum ) {
				s.lastUsedStamp = m_stamp;
				return s.ring;
			}
			if ( !s.used && freeIdx < 0 ) {
				freeIdx = i;
			}
			if ( s.used && s.lastUsedStamp < lruStamp ) {
				lruStamp = s.lastUsedStamp;
				lruIdx = i;
			}
		}

		const int idx = ( freeIdx >= 0 ) ? freeIdx : lruIdx;
		Slot &dst = m_slots[idx];
		dst.used = true;
		dst.entityNum = entityNum;
		dst.saberNum = saberNum;
		dst.bladeNum = bladeNum;
		dst.lastUsedStamp = m_stamp;
		dst.ring.Reset();
		return dst.ring;
	}

private:
	struct Slot {
		bool used = false;
		int entityNum = -1;
		int saberNum = 0;
		int bladeNum = 0;
		uint64_t lastUsedStamp = 0;
		SaberTrailRing ring;
	};

	Slot m_slots[kMaxSlots]{};
	uint64_t m_stamp = 0;
};

} // namespace df3

#endif // DF3_CG_SABER_TRAIL_H
