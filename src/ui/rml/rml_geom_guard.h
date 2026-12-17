/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/
#pragma once

#include <cstddef>

namespace df3 {

constexpr size_t kRmlMaxVertices16 = 0xFFFFu;

// Validate a compiled RmlUi mesh before narrowing indices to 16-bit unsigned short.
// Rejects meshes exceeding 65535 vertices or containing negative / out-of-range indices.
inline bool rml_validate_geometry( size_t vertexCount, const int *indices, size_t indexCount )
{
	if ( vertexCount > kRmlMaxVertices16 ) {
		return false;
	}
	if ( indexCount > 0 && !indices ) {
		return false;
	}
	for ( size_t i = 0; i < indexCount; ++i ) {
		const int idx = indices[i];
		if ( idx < 0 || static_cast<size_t>( idx ) >= vertexCount ) {
			return false;
		}
	}
	return true;
}

} // namespace df3
