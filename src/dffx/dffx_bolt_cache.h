/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-18 / FX-16 (GPU-03): Per-frame socket/bolt transform cache.
// Guarantees each unique (entityId, modelSlot, socketId) is evaluated at most
// once per frame even when dozens of bolted particles/emitters attach to it.

#ifndef DFFX_BOLT_CACHE_H
#define DFFX_BOLT_CACHE_H

#include "dffx/dffx_host.h"
#include "dffx/dffx_types.h"

#include <cstdint>
#include <vector>

namespace dffx {

class BoltCache {
public:
	BoltCache() {
		entries_.reserve( 64 );
	}

	void BeginFrame( uint64_t frameToken ) noexcept {
		if ( frameToken != frameToken_ ) {
			frameToken_ = frameToken;
			entries_.clear();
		}
	}

	void Reset() noexcept {
		frameToken_ = 0;
		entries_.clear();
	}

	size_t CachedCount() const noexcept { return entries_.size(); }

	// Generic resolver usable both via IHost and thin engine bridges.
	template <typename ResolverFn>
	bool ResolveWith(
		int32_t entityId,
		int32_t modelSlot,
		int32_t socketId,
		ResolverFn &&resolver,
		Vec3 &outOrigin,
		Mat3 &outAxis )
	{
		for ( const Entry &e : entries_ ) {
			if ( e.entityId == entityId && e.modelSlot == modelSlot && e.socketId == socketId ) {
				if ( e.valid ) {
					outOrigin = e.origin;
					outAxis = e.axis;
				}
				return e.valid;
			}
		}

		Entry fresh{};
		fresh.entityId = entityId;
		fresh.modelSlot = modelSlot;
		fresh.socketId = socketId;
		fresh.valid = resolver( entityId, modelSlot, socketId, fresh.origin, fresh.axis );
		entries_.push_back( fresh );

		if ( fresh.valid ) {
			outOrigin = fresh.origin;
			outAxis = fresh.axis;
		}
		return fresh.valid;
	}

	bool Resolve(
		IHost &host,
		int32_t entityId,
		int32_t modelSlot,
		int32_t socketId,
		Vec3 &outOrigin,
		Mat3 &outAxis )
	{
		return ResolveWith(
			entityId, modelSlot, socketId,
			[&host]( int32_t ent, int32_t mdl, int32_t sock, Vec3 &o, Mat3 &a ) {
				return host.ResolveSocket( ent, mdl, sock, o, a );
			},
			outOrigin, outAxis );
	}

private:
	struct Entry {
		int32_t entityId = -1;
		int32_t modelSlot = -1;
		int32_t socketId = -1;
		bool valid = false;
		Vec3 origin{};
		Mat3 axis{};
	};

	uint64_t frameToken_ = 0;
	std::vector<Entry> entries_;
};

} // namespace dffx

#endif // DFFX_BOLT_CACHE_H
