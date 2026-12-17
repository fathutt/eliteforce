/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dffx/dffx_registry.h"

#include <cctype>
#include <cstring>

namespace dffx {

EffectLibrary::EffectLibrary() {
	effects_.emplace_back(); // slot 0 reserved as invalid handle
}

std::string EffectLibrary::NormalizeKey( std::string_view name ) {
	std::string out;
	out.reserve( name.size() );
	for ( char ch : name ) {
		if ( ch == '\\' ) {
			out.push_back( '/' );
		} else {
			out.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) ) );
		}
	}
	return out;
}

void EffectLibrary::Clear( EffectId preserveId ) {
	if ( preserveId <= 0 || preserveId >= static_cast<EffectId>( effects_.size() ) || !effects_[preserveId].inUse ) {
		effects_.clear();
		effects_.emplace_back();
		byName_.clear();
		return;
	}

	EffectDesc preserved = std::move( effects_[preserveId] );
	const size_t keepCount = static_cast<size_t>( preserveId ) + 1;
	effects_.assign( keepCount, EffectDesc{} );
	effects_[preserveId] = std::move( preserved );
	byName_.clear();
	if ( !effects_[preserveId].name.empty() ) {
		byName_[NormalizeKey( effects_[preserveId].name )] = preserveId;
	}
}

EffectId EffectLibrary::FindByName( std::string_view name ) const {
	if ( name.empty() ) {
		return 0;
	}
	const auto it = byName_.find( NormalizeKey( name ) );
	return ( it != byName_.end() ) ? it->second : 0;
}

EffectId EffectLibrary::Allocate( std::string_view name, EffectDesc **outDesc ) {
	EffectId chosen = 0;
	for ( size_t i = 1; i < effects_.size(); ++i ) {
		if ( !effects_[i].inUse ) {
			chosen = static_cast<EffectId>( i );
			break;
		}
	}
	if ( chosen == 0 ) {
		chosen = static_cast<EffectId>( effects_.size() );
		effects_.emplace_back();
	}

	EffectDesc &slot = effects_[chosen];
	slot = EffectDesc{};
	slot.inUse = true;
	slot.isCopy = false;
	slot.repeatDelayUs = 300000;
	if ( !name.empty() ) {
		slot.name.assign( name.begin(), name.end() );
		byName_[NormalizeKey( name )] = chosen;
	}

	if ( outDesc ) {
		*outDesc = &slot;
	}
	return chosen;
}

EffectId EffectLibrary::Clone( EffectId srcId, EffectDesc **outDesc ) {
	if ( srcId <= 0 || srcId >= static_cast<EffectId>( effects_.size() ) || !effects_[srcId].inUse ) {
		if ( outDesc ) {
			*outDesc = nullptr;
		}
		return 0;
	}

	const EffectId newId = Allocate( {}, nullptr );
	// Copy by index after Allocate() in case effects_ reallocated.
	effects_[newId] = effects_[srcId];
	effects_[newId].inUse = true;
	effects_[newId].isCopy = true;
	if ( outDesc ) {
		*outDesc = &effects_[newId];
	}
	return newId;
}

EffectDesc *EffectLibrary::Get( EffectId id ) noexcept {
	if ( id <= 0 || id >= static_cast<EffectId>( effects_.size() ) || !effects_[id].inUse ) {
		return nullptr;
	}
	return &effects_[id];
}

const EffectDesc *EffectLibrary::Get( EffectId id ) const noexcept {
	if ( id <= 0 || id >= static_cast<EffectId>( effects_.size() ) || !effects_[id].inUse ) {
		return nullptr;
	}
	return &effects_[id];
}

std::string_view EffectLibrary::NameOf( EffectId id ) const noexcept {
	const EffectDesc *d = Get( id );
	return d ? std::string_view( d->name ) : std::string_view{};
}

size_t EffectLibrary::ActiveCount() const noexcept {
	size_t n = 0;
	for ( size_t i = 1; i < effects_.size(); ++i ) {
		if ( effects_[i].inUse ) {
			++n;
		}
	}
	return n;
}

size_t LoopedEffectTable::Schedule(
	EffectId id,
	int32_t boltInfo,
	bool isPortal,
	int64_t nowUs,
	int64_t repeatDelayUs,
	int64_t loopDurationUs,
	bool isRelative )
{
	size_t idx = entries_.size();
	for ( size_t i = 0; i < entries_.size(); ++i ) {
		if ( entries_[i].id == id &&
			 entries_[i].boltInfo == boltInfo &&
			 entries_[i].portalEffect == isPortal )
		{
			idx = i;
			break;
		}
	}
	if ( idx == entries_.size() ) {
		for ( size_t i = 0; i < entries_.size(); ++i ) {
			if ( entries_[i].id == 0 ) {
				idx = i;
				break;
			}
		}
	}
	if ( idx == entries_.size() ) {
		entries_.emplace_back();
	}

	LoopedEffectEntry &e = entries_[idx];
	e.id = id;
	e.boltInfo = boltInfo;
	e.portalEffect = isPortal;
	e.isRelative = isRelative;
	e.nextTimeUs = nowUs + repeatDelayUs;
	e.stopTimeUs = ( loopDurationUs == 1 || loopDurationUs == 1000 ) ? 0 : ( nowUs + loopDurationUs );
	return idx;
}

bool LoopedEffectTable::Stop( EffectId id, int32_t boltInfo, bool isPortal ) noexcept {
	for ( LoopedEffectEntry &e : entries_ ) {
		if ( e.id == id && e.boltInfo == boltInfo && e.portalEffect == isPortal ) {
			e = LoopedEffectEntry{};
			return true;
		}
	}
	return false;
}

namespace {

template <typename T>
void AppendPod( std::vector<uint8_t> &dst, const T &val ) {
	const size_t at = dst.size();
	dst.resize( at + sizeof( T ) );
	std::memcpy( dst.data() + at, &val, sizeof( T ) );
}

template <typename T>
bool ReadPod( const uint8_t *data, size_t size, size_t &off, T &out ) {
	if ( off + sizeof( T ) > size ) {
		return false;
	}
	std::memcpy( &out, data + off, sizeof( T ) );
	off += sizeof( T );
	return true;
}

} // namespace

void LoopedEffectTable::Serialize( const EffectLibrary &lib, std::vector<uint8_t> &outBytes ) const {
	outBytes.clear();

	std::vector<const LoopedEffectEntry *> active;
	active.reserve( entries_.size() );
	for ( const LoopedEffectEntry &e : entries_ ) {
		if ( e.id > 0 ) {
			active.push_back( &e );
		}
	}

	const uint32_t version = kDffxVersion;
	const uint32_t count = static_cast<uint32_t>( active.size() );
	AppendPod( outBytes, version );
	AppendPod( outBytes, count );

	for ( const LoopedEffectEntry *e : active ) {
		const std::string_view name = lib.NameOf( e->id );
		const uint32_t nameLen = static_cast<uint32_t>( name.size() );
		AppendPod( outBytes, e->id );
		AppendPod( outBytes, e->boltInfo );
		AppendPod( outBytes, e->nextTimeUs );
		AppendPod( outBytes, e->stopTimeUs );
		const uint8_t flags = static_cast<uint8_t>( ( e->portalEffect ? 1u : 0u ) | ( e->isRelative ? 2u : 0u ) );
		AppendPod( outBytes, flags );
		AppendPod( outBytes, nameLen );
		if ( nameLen > 0 ) {
			const size_t at = outBytes.size();
			outBytes.resize( at + nameLen );
			std::memcpy( outBytes.data() + at, name.data(), nameLen );
		}
	}
}

bool LoopedEffectTable::Deserialize( const uint8_t *data, size_t size, std::vector<LoopedEffectEntry> &outEntries ) const {
	outEntries.clear();
	if ( !data || size < 8 ) {
		return false;
	}

	size_t off = 0;
	uint32_t version = 0;
	uint32_t count = 0;
	if ( !ReadPod( data, size, off, version ) || !ReadPod( data, size, off, count ) ) {
		return false;
	}
	if ( version != kDffxVersion || count > 65536u ) {
		return false;
	}

	outEntries.reserve( count );
	for ( uint32_t i = 0; i < count; ++i ) {
		LoopedEffectEntry e{};
		uint8_t flags = 0;
		uint32_t nameLen = 0;
		if ( !ReadPod( data, size, off, e.id ) ||
			 !ReadPod( data, size, off, e.boltInfo ) ||
			 !ReadPod( data, size, off, e.nextTimeUs ) ||
			 !ReadPod( data, size, off, e.stopTimeUs ) ||
			 !ReadPod( data, size, off, flags ) ||
			 !ReadPod( data, size, off, nameLen ) )
		{
			outEntries.clear();
			return false;
		}
		if ( nameLen > 1024u || off + nameLen > size ) {
			outEntries.clear();
			return false;
		}
		e.portalEffect = ( flags & 1u ) != 0u;
		e.isRelative = ( flags & 2u ) != 0u;
		if ( nameLen > 0 ) {
			e.effectName.assign( reinterpret_cast<const char *>( data + off ), nameLen );
			off += nameLen;
		}
		outEntries.push_back( std::move( e ) );
	}
	return off == size;
}

} // namespace dffx
