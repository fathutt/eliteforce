/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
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

// tr_image.c

#include "tr_local.h"
#include "tr_common.h"

#include <map>

// makeup a nice clean, consistant name to query for and file under, for map<> usage...
//
char *GenerateImageMappingName( const char *name )
{
	static char sName[MAX_QPATH];
	int		i=0;
	char	letter;

	while (name[i] != '\0' && i<MAX_QPATH-1)
	{
		letter = tolower((unsigned char)name[i]);
		if (letter =='.') break;				// don't include extension
		if (letter =='\\') letter = '/';		// damn path names
		sName[i++] = letter;
	}
	sName[i]=0;

	return &sName[0];
}

static float R_BytesPerTex (int format)
{
	switch ( format ) {
	case 1:
		//"I    "
		return 1;
		break;
	case 2:
		//"IA   "
		return 2;
		break;
	case 3:
		//"RGB  "
		return glConfig.colorBits/8.0f;
		break;
	case 4:
		//"RGBA "
		return glConfig.colorBits/8.0f;
		break;

	case GL_RGBA4:
		//"RGBA4"
		return 2;
		break;
	case GL_RGB5:
		//"RGB5 "
		return 2;
		break;

	case GL_RGBA8:
		//"RGBA8"
		return 4;
		break;
	case GL_RGB8:
		//"RGB8"
		return 4;
		break;

	case GL_RGB4_S3TC:
		//"S3TC "
		return 0.33333f;
		break;
	case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
		//"DXT1 "
		return 0.33333f;
		break;
	case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
		//"DXT5 "
		return 1;
		break;
	default:
		//"???? "
		return 4;
	}
}

/*
===============
R_SumOfUsedImages
===============
*/
float R_SumOfUsedImages( qboolean bUseFormat )
{
	int	total = 0;
	image_t *pImage;
	return total;
}

/*
===============
R_ImageList_f
===============
*/
void R_ImageList_f( void ) {
	const image_t *image;
	int i, estTotalSize = 0;

	CL_RefPrintf( PRINT_ALL, "\n -n- --w-- --h-- type  -size- mipmap --name-------\n" );

	for ( i = 0; i < tr.images.count; i++ )
	{
		const char *yesno[] = {"no ", "yes"};
		const char *format = "???? ";
		const char *sizeSuffix;
		int estSize;
		int displaySize;

		image = tr.images.items[i];

		// A hole. A map change destroys the generated pictures and leaves the
		// slot empty rather than compacting, because image_t::index addresses a
		// descriptor slot - see R_DropGeneratedImages.
		if ( image == nullptr ) {
			continue;
		}

		// The same arithmetic the keep-budget uses, from the one place that has
		// it - LOAD-07. Two copies of an estimate are two answers to one question.
		estSize = R_ImageEstimatedBytes( image );

		switch ( image->internalFormat )
		{
			// NAMED FOR WHAT THEY ARE. Both of these said "RGBA", which is
			// the channel layout after the hardware has unpacked a block - and
			// that is precisely the thing this column exists to distinguish.
			// It cost a lane: a check anchored on the format text stopped
			// matching the moment colour art moved to the sRGB block, and the
			// message it printed was about a texture size ceiling that had
			// nothing to do with it.
			case VK_FORMAT_BC3_UNORM_BLOCK:
				format = "DXT5 ";
				break;
			case VK_FORMAT_BC3_SRGB_BLOCK:
				format = "sDXT ";
				break;
			case VK_FORMAT_BC4_UNORM_BLOCK:
			case VK_FORMAT_BC4_SNORM_BLOCK:
				format = "BC4  ";
				break;
			case VK_FORMAT_BC5_UNORM_BLOCK:
			case VK_FORMAT_BC5_SNORM_BLOCK:
				format = "BC5  ";
				break;
			case VK_FORMAT_BC6H_UFLOAT_BLOCK:
			case VK_FORMAT_BC6H_SFLOAT_BLOCK:
				format = "BC6H ";
				break;
			case VK_FORMAT_BC7_UNORM_BLOCK:
				format = "BC7  ";
				break;
			case VK_FORMAT_BC7_SRGB_BLOCK:
				format = "sBC7 ";
				break;
			case VK_FORMAT_B8G8R8A8_UNORM:
				format = "BGRA ";
				break;
			case VK_FORMAT_R8G8B8A8_UNORM:
				format = "RGBA ";
				break;
			// The colour ones, told apart from the data ones by name, because
			// which is which is now the difference between a picture and a set
			// of numbers - see IMGFLAG_LINEAR.
			case VK_FORMAT_R8G8B8A8_SRGB:
				format = "sRGB ";
				break;
			case VK_FORMAT_B8G8R8A8_SRGB:
				format = "sBGR ";
				break;
			case VK_FORMAT_R8G8B8_UNORM:
				format = "RGB  ";
				break;
			case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
				format = "RGBA ";
				break;
			case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
				format = "RGB  ";
				break;
		}


		sizeSuffix = "b ";
		displaySize = estSize;

		if ( displaySize >= 2048 )
		{
			displaySize = ( displaySize + 1023 ) / 1024;
			sizeSuffix = "kb";
		}

		if ( displaySize >= 2048 )
		{
			displaySize = ( displaySize + 1023 ) / 1024;
			sizeSuffix = "Mb";
		}

		if ( displaySize >= 2048 )
		{
			displaySize = ( displaySize + 1023 ) / 1024;
			sizeSuffix = "Gb";
		}

		CL_RefPrintf( PRINT_ALL, " %3i %5i %5i %s %4i%s %s %s\n", i, image->uploadWidth, image->uploadHeight, format, displaySize, sizeSuffix, yesno[(int)image->mipmap], image->imgName );
		estTotalSize += estSize;
	}

	CL_RefPrintf( PRINT_ALL, " -----------------------\n" );
	CL_RefPrintf( PRINT_ALL, " approx %i kbytes\n", (estTotalSize + 1023) / 1024 );
	CL_RefPrintf( PRINT_ALL, " %i total images\n\n", tr.images.count );
}

/*
=================
R_InitFogTable
=================
*/
void R_InitFogTable( void ) {
	int		i;
	float	d;
	float	exp;

	exp = 0.5;

	for ( i = 0 ; i < FOG_TABLE_SIZE ; i++ ) {
		// powf, not pow. Measured, not assumed: this file is C++, so pow(float,
		// float) already resolves to the float overload - the object code is
		// byte-identical and both spellings emit a call to powf. Upstream writes
		// powf; matching it means the reader does not have to know that rule.
		// Not the same case as section 40.1, where the file moved from C to C++
		// and the resolution really did change under an unchanged source line.
		d = powf( (float)i/(FOG_TABLE_SIZE-1), exp );

		tr.fogTable[i] = d;
	}
}

/*
================
R_FogFactor

Returns a 0.0 to 1.0 fog density value
This is called for each texel of the fog texture on startup
and for each vertex of transparent shaders in fog dynamically
================
*/
float	R_FogFactor( float s, float t ) {
	float	d;

	s -= 1.0/512;
	if ( s < 0 ) {
		return 0;
	}
	if ( t < 1.0/32 ) {
		return 0;
	}
	if ( t < 31.0/32 ) {
		s *= (t - 1.0f/32.0f) / (30.0f/32.0f);
	}

	// we need to leave a lot of clamp range
	s *= 8;

	if ( s > 1.0 ) {
		s = 1.0;
	}

	d = tr.fogTable[(uint32_t)(s * (FOG_TABLE_SIZE - 1))];

	return d;
}
