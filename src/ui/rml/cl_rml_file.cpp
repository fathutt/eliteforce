/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi's file interface, on the engine's file system.
//
// The default one is stdio against the working directory, which would see
// exactly none of the game's data: everything the engine reads comes out of a
// search path of directories and pk3 archives, and a document that can only be
// loaded from a loose file beside the executable is a document that cannot ship.
//
// The whole of this file is LoadFile. RmlUi's other five methods exist for a
// streaming reader, and this one reads the file whole and hands it over -
// documents are kilobytes, the engine's own reader already works that way, and
// a partial read of an RML file is not a thing anybody wants to debug.

#ifdef DF3_RMLUI
#include <RmlUi/Core.h>
#endif

#include "client/client.h"
#include "cl_rml.h"

#ifdef DF3_RMLUI

// One open file: the bytes, and how far through them the reader is. The engine
// hands back a buffer rather than a stream, so seeking is arithmetic.
struct Df3RmlFile {
	Rml::String	data;
	size_t		pos = 0;
};

class Df3RmlFileInterface : public Rml::FileInterface
{
public:
	Rml::FileHandle Open( const Rml::String &path ) override
	{
		void *buffer = nullptr;
		const long length = FS_ReadFile( path.c_str(), &buffer );

		if ( length < 0 || !buffer ) {
			return (Rml::FileHandle)0;
		}

		Df3RmlFile *file = new Df3RmlFile;
		file->data.assign( (const char *)buffer, (size_t)length );
		FS_FreeFile( buffer );

		return (Rml::FileHandle)file;
	}

	void Close( Rml::FileHandle handle ) override
	{
		delete (Df3RmlFile *)handle;
	}

	size_t Read( void *buffer, size_t size, Rml::FileHandle handle ) override
	{
		Df3RmlFile *file = (Df3RmlFile *)handle;

		if ( !file ) {
			return 0;
		}

		const size_t left = file->data.size() - file->pos;
		const size_t take = ( size < left ) ? size : left;

		if ( take ) {
			memcpy( buffer, file->data.data() + file->pos, take );
			file->pos += take;
		}
		return take;
	}

	bool Seek( Rml::FileHandle handle, long offset, int origin ) override
	{
		Df3RmlFile *file = (Df3RmlFile *)handle;

		if ( !file ) {
			return false;
		}

		long base = 0;
		switch ( origin ) {
		case SEEK_SET: base = 0; break;
		case SEEK_CUR: base = (long)file->pos; break;
		case SEEK_END: base = (long)file->data.size(); break;
		default: return false;
		}

		const long want = base + offset;

		// Refused rather than clamped. A seek past the end that quietly lands on
		// the end turns a caller's arithmetic error into a short read somewhere
		// else, which is the shape that takes a day.
		if ( want < 0 || (size_t)want > file->data.size() ) {
			return false;
		}

		file->pos = (size_t)want;
		return true;
	}

	size_t Tell( Rml::FileHandle handle ) override
	{
		const Df3RmlFile *file = (const Df3RmlFile *)handle;
		return file ? file->pos : 0;
	}

	size_t Length( Rml::FileHandle handle ) override
	{
		const Df3RmlFile *file = (const Df3RmlFile *)handle;
		return file ? file->data.size() : 0;
	}
};

static Df3RmlFileInterface rml_files;

Rml::FileInterface *CL_RmlFileInterface( void )
{
	return &rml_files;
}

#endif // DF3_RMLUI
