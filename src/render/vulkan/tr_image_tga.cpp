/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "../../server/exe_headers.h"

#include "tr_common.h"

#include "tr_image_tga_decode.h"

// Reading the file, and nothing else.

// THE DECODE, WITH THE FILE ALREADY IN MEMORY - LOAD-01.
void LoadTGAFromBuffer( const char *name, byte *buffer, long len, byte **pic, int *width, int *height )
{
	tgaImage_t	info;
	const char	*bad;

	*pic = nullptr;

	if ( !buffer || len < 0 ) {
		return;
	}

	bad = TGA_ReadHeader( (const unsigned char *)buffer, (size_t)len, &info );
	if ( bad ) {
		R_ImageDecodePrintf( PRINT_ALL, S_COLOR_YELLOW "LoadTGA: %s: %s\n", name, bad );
		return;
	}

	byte *pRGBA = (byte *)R_ImageAllocPixels( info.outBytes );
	if ( pRGBA == nullptr ) {
		R_ImageDecodePrintf( PRINT_ALL, S_COLOR_YELLOW "LoadTGA: %s: out of memory for %u bytes\n",
			name, (unsigned int)info.outBytes );
		return;
	}

	bad = TGA_Decode( (const unsigned char *)buffer, (size_t)len, &info, (unsigned char *)pRGBA );
	if ( bad ) {
		// The picture is kept. A file that ends early has decoded as much as it
		// carried and the rest is transparent black, which is a better answer
		// than no texture at all for the one case this is likely to be: a
		// download or an archive that lost its tail.
		R_ImageDecodePrintf( PRINT_ALL, S_COLOR_YELLOW "LoadTGA: %s: %s\n", name, bad );
	}

	if ( width ) {
		*width = info.width;
	}
	if ( height ) {
		*height = info.height;
	}
	*pic = pRGBA;
}

void LoadTGA ( const char *name, byte **pic, int *width, int *height)
{
	byte	*buffer = nullptr;
	long	len;

	*pic = nullptr;

	len = R_ImageReadFile( name, (void **)&buffer );
	if ( !buffer ) {
		return;
	}

	LoadTGAFromBuffer( name, buffer, len, pic, width, height );

	FS_FreeFile( buffer );
}
