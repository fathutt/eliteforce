/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// LOAD-08: Bounded thread-safe background preload cache for next-map assets
// (level/<map>.dfw, light/<map>.dfl, level/<map>.dfnav, level/<map>.dfmap)
// and nextmap command parser. Pure C++20 with zero engine dependencies.

#include <stddef.h>
#include <stdint.h>

#include <cctype>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace df3
{

// Parse a nextmap command string (e.g. "map kejim", "devmap yavin1b",
// "maptransition kor2 spawn1") and extract the target map name.
// Returns empty string for non-map commands ("disconnect", "", etc.).
inline std::string ParseNextMapCommand( const char *cmd )
{
	if ( !cmd || !cmd[0] ) {
		return {};
	}
	const char *p = cmd;
	while ( *p && std::isspace( static_cast<unsigned char>( *p ) ) ) {
		++p;
	}
	const char *v0 = p;
	while ( *p && !std::isspace( static_cast<unsigned char>( *p ) ) && *p != ';' ) {
		++p;
	}
	std::string verb( v0, (size_t)( p - v0 ) );
	for ( char &c : verb ) {
		c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
	}
	if ( verb != "map" && verb != "devmap" && verb != "devmapbsp"
		 && verb != "devmapmdl" && verb != "devmapall" && verb != "maptransition" ) {
		return {};
	}
	while ( *p && std::isspace( static_cast<unsigned char>( *p ) ) ) {
		++p;
	}
	if ( *p == '"' ) {
		++p;
	}
	const char *m0 = p;
	while ( *p && !std::isspace( static_cast<unsigned char>( *p ) ) && *p != ';' && *p != '"' ) {
		++p;
	}
	std::string map( m0, (size_t)( p - m0 ) );
	// Strip optional .dfw / .bsp extension if present.
	if ( map.size() > 4 ) {
		std::string ext = map.substr( map.size() - 4 );
		for ( char &c : ext ) c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
		if ( ext == ".dfw" || ext == ".bsp" ) {
			map.resize( map.size() - 4 );
		}
	}
	return map;
}

class PreloadCache
{
public:
	static constexpr size_t kDefaultMaxBytes = 64ULL * 1024ULL * 1024ULL;

	explicit PreloadCache( size_t maxBytes = kDefaultMaxBytes )
		: m_maxBytes( maxBytes )
	{
	}

	static std::string NormalizeKey( const char *qpath )
	{
		std::string out;
		if ( !qpath ) {
			return out;
		}
		while ( *qpath == '/' || *qpath == '\\' ) {
			++qpath;
		}
		for ( ; *qpath; ++qpath ) {
			unsigned char c = static_cast<unsigned char>( *qpath );
			if ( c == '\\' ) {
				out.push_back( '/' );
			} else if ( c >= 'A' && c <= 'Z' ) {
				out.push_back( static_cast<char>( c - 'A' + 'a' ) );
			} else {
				out.push_back( static_cast<char>( c ) );
			}
		}
		return out;
	}

	// Insert preloaded bytes under key and VFS generation.
	// retain=true keeps entry across multiple readers (e.g. .dfw read by CM, renderer, physics)
	// until Clear() is called; retain=false evicts immediately on first Take().
	bool Put( const char *qpath, int generation, std::vector<uint8_t> bytes, bool retain )
	{
		const std::string key = NormalizeKey( qpath );
		if ( key.empty() || bytes.size() > m_maxBytes ) {
			return false;
		}

		std::lock_guard<std::mutex> lock( m_mutex );
		if ( m_generation != generation ) {
			ClearLocked();
			m_generation = generation;
		}

		auto existing = m_entries.find( key );
		if ( existing != m_entries.end() ) {
			m_usedBytes -= existing->second.bytes.size();
			existing->second.bytes = std::move( bytes );
			existing->second.retain = retain;
			m_usedBytes += existing->second.bytes.size();
			EvictIfNeededLocked( key );
			return true;
		}

		while ( !m_order.empty() && m_usedBytes + bytes.size() > m_maxBytes ) {
			const std::string oldest = m_order.front();
			m_order.pop_front();
			auto it = m_entries.find( oldest );
			if ( it != m_entries.end() ) {
				m_usedBytes -= it->second.bytes.size();
				m_entries.erase( it );
			}
		}

		if ( m_usedBytes + bytes.size() > m_maxBytes ) {
			return false;
		}

		m_usedBytes += bytes.size();
		m_entries.emplace( key, Entry{ std::move( bytes ), retain } );
		m_order.push_back( key );
		return true;
	}

	// Fetch bytes if present and matching VFS generation.
	// If retain==false, moves bytes out and evicts the entry immediately.
	bool Take( const char *qpath, int generation, std::vector<uint8_t> &out )
	{
		out.clear();
		const std::string key = NormalizeKey( qpath );
		if ( key.empty() ) {
			return false;
		}

		std::lock_guard<std::mutex> lock( m_mutex );
		if ( m_generation != generation ) {
			return false;
		}
		auto it = m_entries.find( key );
		if ( it == m_entries.end() ) {
			return false;
		}
		if ( it->second.retain ) {
			out = it->second.bytes;
		} else {
			m_usedBytes -= it->second.bytes.size();
			out = std::move( it->second.bytes );
			m_entries.erase( it );
		}
		++m_hits;
		return true;
	}

	void Clear()
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		ClearLocked();
	}

	// Evict only retained entries (e.g. .dfw after level load), keeping
	// single-use entries (e.g. .dfmap consumed on first CA_ACTIVE frame).
	void ClearRetained()
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		for ( auto it = m_entries.begin(); it != m_entries.end(); ) {
			if ( it->second.retain ) {
				m_usedBytes -= it->second.bytes.size();
				it = m_entries.erase( it );
			} else {
				++it;
			}
		}
		std::deque<std::string> remaining;
		for ( const auto &k : m_order ) {
			if ( m_entries.find( k ) != m_entries.end() ) {
				remaining.push_back( k );
			}
		}
		m_order.swap( remaining );
	}

	size_t UsedBytes() const
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		return m_usedBytes;
	}

	size_t EntryCount() const
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		return m_entries.size();
	}

	uint64_t HitCount() const
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		return m_hits;
	}

private:
	struct Entry
	{
		std::vector<uint8_t>	bytes;
		bool					retain = false;
	};

	void ClearLocked()
	{
		m_entries.clear();
		m_order.clear();
		m_usedBytes = 0;
	}

	void EvictIfNeededLocked( const std::string &keepKey )
	{
		while ( !m_order.empty() && m_usedBytes > m_maxBytes ) {
			const std::string oldest = m_order.front();
			m_order.pop_front();
			if ( oldest == keepKey ) {
				continue;
			}
			auto it = m_entries.find( oldest );
			if ( it != m_entries.end() ) {
				m_usedBytes -= it->second.bytes.size();
				m_entries.erase( it );
			}
		}
	}

	mutable std::mutex						m_mutex;
	size_t									m_maxBytes = kDefaultMaxBytes;
	size_t									m_usedBytes = 0;
	int										m_generation = 0;
	uint64_t								m_hits = 0;
	std::unordered_map<std::string, Entry>	m_entries;
	std::deque<std::string>					m_order;
};

} // namespace df3
