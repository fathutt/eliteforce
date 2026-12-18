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

#include "../server/exe_headers.h"
#include "core/cinematic_skip.h"

/*****************************************************************************
 * name:		cl_cin.c
 *
 * desc:		video and cinematic playback
 *
 * $Archive: /MissionPack/src/client/cl_cin.c $
 * $Author: Ttimo $
 * $Revision: 82 $
 * $Modtime: 4/13/01 4:48p $
 * $Date: 4/13/01 4:48p $
 *
 * cl_glconfig.hwtype trtypes 3dfx/ragepro need 256x256
 *
 *****************************************************************************/

#include "client.h"
#include "../core/game_desc.h"
#include "ui/rml/cl_rml.h"
#include "client_ui.h"	// CHC
#include "audio/snd_local.h"
#include "core/stringed_ingame.h"
#include "../core/roq_check.h"
#include "asset/video_source.h"
#include "asset/video_source_webm.h"
#include "asset/cin_timeline.h"
#include "../core/preload_cache.h"

#define MAXSIZE				8
#define MINSIZE				4

#define DEFAULT_CIN_WIDTH	512
#define DEFAULT_CIN_HEIGHT	512

#define ROQ_QUAD			0x1000
#define ROQ_QUAD_INFO		0x1001
#define ROQ_CODEBOOK		0x1002
#define ROQ_QUAD_VQ			0x1011
#define ROQ_QUAD_JPEG		0x1012
#define ROQ_QUAD_HANG		0x1013
#define ROQ_PACKET			0x1030
#define ZA_SOUND_MONO		0x1020
#define ZA_SOUND_STEREO		0x1021

#define MAX_VIDEO_HANDLES	16

extern void S_CIN_StopSound(sfxHandle_t sfxHandle);
static qboolean RoQ_init( void );

/******************************************************************************
*
* Class:		trFMV
*
* Description:	RoQ/RnR manipulation routines
*				not entirely complete for first run
*
******************************************************************************/

static	long				ROQ_YY_tab[256];
static	long				ROQ_UB_tab[256];
static	long				ROQ_UG_tab[256];
static	long				ROQ_VG_tab[256];
static	long				ROQ_VR_tab[256];
static	unsigned short		vq2[256*16*4];
static	unsigned short		vq4[256*64*4];
static	unsigned short		vq8[256*256*4];

typedef struct {
	byte				linbuf[DEFAULT_CIN_WIDTH*DEFAULT_CIN_HEIGHT*4*2];
	byte				file[65536];
	short				sqrTable[256];

	int					mcomp[256];
	byte				*qStatus[2][32768];

	long				oldXOff, oldYOff, oldysize, oldxsize;

	int					currentHandle;
} cinematics_t;

typedef struct {
	char				fileName[MAX_OSPATH];
	int					CIN_WIDTH, CIN_HEIGHT;
	int					xpos, ypos, width, height;
	qboolean			looping, holdAtEnd, holdAtStart, dirty, alterGameState, silent, shader;
	fileHandle_t		iFile;	// 0 = none
	e_status			status;
	int64_t				startTime;
	int64_t				lastTime;
	long				tfps;
	long				RoQPlayed;
	long				ROQSize;
	unsigned int		RoQFrameSize;
	long				onQuad;
	long				numQuads;
	long				samplesPerLine;
	unsigned int		roq_id;
	long				screenDelta;

	void ( *VQ0)(byte *status, void *qdata, unsigned int dataLen );
	void ( *VQ1)(byte *status, void *qdata, unsigned int dataLen );
	void ( *VQNormal)(byte *status, void *qdata, unsigned int dataLen );
	void ( *VQBuffer)(byte *status, void *qdata, unsigned int dataLen );

	long        samplesPerPixel;        // defaults to 2
	byte*				gray;
	unsigned int		xsize, ysize, maxsize, minsize;

	qboolean		half, smootheddouble, inMemory;
	long				normalBuffer0;
	long				roq_flags;
	long				roqF0;
	long				roqF1;
	long				t[2];
	long				roqFPS;
	int					playonwalls;
	byte*				buf;
	long				drawX, drawY;
	sfxHandle_t	hSFX;	// 0 = none
	qboolean	decoupledAudio;	// CIN-16: OpenAL stem streams own audio & master clock
	df3::cin::TimelineRunner *timeline;	// CIN-16: timed sound & UI-08 subtitle cues
	df3::video::IFrameSource *source;	// CIN-06/07 pluggable frame source (non-null for WebM/VP9)
} cin_cache;

static cinematics_t		cin;
static cin_cache		cinTable[MAX_VIDEO_HANDLES];
static int				currentHandle = -1;
static int				CL_handle = -1;
static int64_t			CL_iPlaybackStartTime;	// so I can stop users quitting playback <1 second after it starts (usec)

// Raw video audio streams through OpenAL's dedicated cinematic source (SND-12).


void CIN_CloseAllVideos(void) {
	int		i;

	for ( i = 0 ; i < MAX_VIDEO_HANDLES ; i++ ) {
		if (cinTable[i].fileName[0] != 0 ) {
			CIN_StopCinematic(i);
		}
	}
}


static int CIN_HandleForVideo(void) {
	int		i;

	for ( i = 0 ; i < MAX_VIDEO_HANDLES ; i++ ) {
		if ( cinTable[i].fileName[0] == 0 ) {
			return i;
		}
	}
	Com_Error( ERR_DROP, "CIN_HandleForVideo: none free" );
	return -1;
}




// RllSetupTable
static void RllSetupTable( void )
{
	int z;

	for (z=0;z<128;z++) {
		cin.sqrTable[z] = (short)(z*z);
		cin.sqrTable[z+128] = (short)(-cin.sqrTable[z]);
	}
}



// RllDecodeMonoToMono
/*
static long RllDecodeMonoToMono(unsigned char *from,short *to,unsigned int size,char signedOutput ,unsigned short flag)
{
	unsigned int z;
	int prev;

	if (signedOutput)
		prev =  flag - 0x8000;
	else
		prev = flag;

	for (z=0;z<size;z++) {
		prev = to[z] = (short)(prev + cin.sqrTable[from[z]]);
	}
	return size;	//*sizeof(short));
}
*/

// RllDecodeMonoToStereo
static long RllDecodeMonoToStereo(unsigned char *from,short *to,unsigned int size,char signedOutput,unsigned short flag)
{
	unsigned int z;
	int prev;

	if (signedOutput)
		prev =  flag - 0x8000;
	else
		prev = flag;

	for (z = 0; z < size; z++) {
		prev = (short)(prev + cin.sqrTable[from[z]]);
		to[z*2+0] = to[z*2+1] = (short)(prev);
	}

	return size;	// * 2 * sizeof(short));
}


// RllDecodeStereoToStereo
static long RllDecodeStereoToStereo(unsigned char *from,short *to,unsigned int size,char signedOutput, unsigned short flag)
{
	unsigned int z;
	unsigned char *zz = from;
	int	prevL, prevR;

	if (signedOutput) {
		prevL = (flag & 0xff00) - 0x8000;
		prevR = ((flag & 0x00ff) << 8) - 0x8000;
	} else {
		prevL = flag & 0xff00;
		prevR = (flag & 0x00ff) << 8;
	}

	const unsigned int pairs = size & ~1u;
	for (z = 0; z < pairs; z += 2) {
                prevL = (short)(prevL + cin.sqrTable[*zz++]);
                prevR = (short)(prevR + cin.sqrTable[*zz++]);
                to[z+0] = (short)(prevL);
                to[z+1] = (short)(prevR);
	}

	return (pairs >> 1);	//*sizeof(short));
}


// RllDecodeStereoToMono
/*
static long RllDecodeStereoToMono(unsigned char *from,short *to,unsigned int size,char signedOutput, unsigned short flag)
{
	unsigned int z;
	int prevL,prevR;

	if (signedOutput) {
		prevL = (flag & 0xff00) - 0x8000;
		prevR = ((flag & 0x00ff) << 8) -0x8000;
	} else {
		prevL = flag & 0xff00;
		prevR = (flag & 0x00ff) << 8;
	}

	for (z=0;z<size;z+=1) {
		prevL= prevL + cin.sqrTable[from[z*2]];
		prevR = prevR + cin.sqrTable[from[z*2+1]];
		to[z] = (short)((prevL + prevR)/2);
	}

	return size;
}
*/
/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void move8_32( byte *src, byte *dst, int spl )
{
	int i;

	for(i = 0; i < 8; ++i)
	{
		memcpy(dst, src, 32);
		src += spl;
		dst += spl;
	}
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void move4_32( byte *src, byte *dst, int spl  )
{
	int i;

	for(i = 0; i < 4; ++i)
	{
		memcpy(dst, src, 16);
		src += spl;
		dst += spl;
	}
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void blit8_32( byte *src, byte *dst, int spl  )
{
	int i;

	for(i = 0; i < 8; ++i)
	{
		memcpy(dst, src, 32);
		src += 32;
		dst += spl;
	}
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/
static void blit4_32( byte *src, byte *dst, int spl  )
{
	int i;

	for(i = 0; i < 4; ++i)
	{
		memmove(dst, src, 16);
		src += 16;
		dst += spl;
	}
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void blit2_32( byte *src, byte *dst, int spl  )
{
	memcpy(dst, src, 8);
	memcpy(dst+spl, src+8, 8);
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static qboolean DF3_RoqMotionInLinbuf( const byte *src, int spl, int blockW, int blockH )
{
	const byte * const base = cin.linbuf;
	const byte * const end = cin.linbuf + sizeof( cin.linbuf );
	if ( src < base || src >= end || spl < 0 ) {
		return qfalse;
	}
	const size_t span = (size_t)( blockH - 1 ) * (size_t)spl + (size_t)blockW * 4u;
	return ( (size_t)( end - src ) >= span ) ? qtrue : qfalse;
}

static void blitVQQuad32fs( byte **status, unsigned char *data, unsigned int dataLen )
{
unsigned short	newd, celdata, code;
unsigned int	index, i;
int		spl;
const unsigned char * const dataEnd = data + dataLen;

	if ( !status || !status[0] ) {
		cinTable[currentHandle].status = FMV_EOF;
		return;
	}

	newd	= 0;
	celdata = 0;
	index	= 0;

        spl = cinTable[currentHandle].samplesPerLine;

	do {
		if (!newd) {
			if ( data + 2 > dataEnd ) {
				cinTable[currentHandle].status = FMV_EOF;
				return;
			}
			newd = 7;
			celdata = data[0] + data[1]*256;
			data += 2;
		} else {
			newd--;
		}

		code = (unsigned short)(celdata&0xc000);
		celdata <<= 2;

		switch (code) {
			case	0x8000:													// vq code
				if ( data + 1 > dataEnd ) {
					cinTable[currentHandle].status = FMV_EOF;
					return;
				}
				blit8_32( (byte *)&vq8[(*data)*128], status[index], spl );
				data++;
				index += 5;
				break;
			case	0xc000:													// drop
				index++;													// skip 8x8
				for(i=0;i<4;i++) {
					if ( !status[index] ) {
						cinTable[currentHandle].status = FMV_EOF;
						return;
					}
					if (!newd) {
						if ( data + 2 > dataEnd ) {
							cinTable[currentHandle].status = FMV_EOF;
							return;
						}
						newd = 7;
						celdata = data[0] + data[1]*256;
						data += 2;
					} else {
						newd--;
					}

					code = (unsigned short)(celdata&0xc000); celdata <<= 2;

					switch (code) {											// code in top two bits of code
						case	0x8000:										// 4x4 vq code
							if ( data + 1 > dataEnd ) {
								cinTable[currentHandle].status = FMV_EOF;
								return;
							}
							blit4_32( (byte *)&vq4[(*data)*32], status[index], spl );
							data++;
							break;
						case	0xc000:										// 2x2 vq code
							if ( data + 4 > dataEnd ) {
								cinTable[currentHandle].status = FMV_EOF;
								return;
							}
							blit2_32( (byte *)&vq2[(*data)*8], status[index], spl );
							data++;
							blit2_32( (byte *)&vq2[(*data)*8], status[index]+8, spl );
							data++;
							blit2_32( (byte *)&vq2[(*data)*8], status[index]+spl*2, spl );
							data++;
							blit2_32( (byte *)&vq2[(*data)*8], status[index]+spl*2+8, spl );
							data++;
							break;
						case	0x4000:										// motion compensation
							if ( data + 1 > dataEnd ) {
								cinTable[currentHandle].status = FMV_EOF;
								return;
							}
							{
								byte *src = status[index] + cin.mcomp[(*data)];
								if ( DF3_RoqMotionInLinbuf( src, spl, 4, 4 ) ) {
									move4_32( src, status[index], spl );
								}
							}
							data++;
							break;
					}
					index++;
				}
				break;
			case	0x4000:													// motion compensation
				if ( data + 1 > dataEnd ) {
					cinTable[currentHandle].status = FMV_EOF;
					return;
				}
				{
					byte *src = status[index] + cin.mcomp[(*data)];
					if ( DF3_RoqMotionInLinbuf( src, spl, 8, 8 ) ) {
						move8_32( src, status[index], spl );
					}
				}
				data++;
				index += 5;
				break;
			case	0x0000:
				index += 5;
				break;
		}
	} while ( status[index] != nullptr );
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void ROQ_GenYUVTables( void )
{
	float t_ub,t_vr,t_ug,t_vg;
	long i;

	t_ub = (1.77200f/2.0f) * (float)(1<<6) + 0.5f;
	t_vr = (1.40200f/2.0f) * (float)(1<<6) + 0.5f;
	t_ug = (0.34414f/2.0f) * (float)(1<<6) + 0.5f;
	t_vg = (0.71414f/2.0f) * (float)(1<<6) + 0.5f;
	for(i=0;i<256;i++) {
		float x = (float)(2 * i - 255);

		ROQ_UB_tab[i] = (long)( ( t_ub * x) + (1<<5));
		ROQ_VR_tab[i] = (long)( ( t_vr * x) + (1<<5));
		ROQ_UG_tab[i] = (long)( (-t_ug * x)		 );
		ROQ_VG_tab[i] = (long)( (-t_vg * x) + (1<<5));
		ROQ_YY_tab[i] = (long)( (i << 6) | (i >> 2) );
	}
}

#define VQ2TO4(a,b,c,d) { \
    	*c++ = a[0];	\
	*d++ = a[0];	\
	*d++ = a[0];	\
	*c++ = a[1];	\
	*d++ = a[1];	\
	*d++ = a[1];	\
	*c++ = b[0];	\
	*d++ = b[0];	\
	*d++ = b[0];	\
	*c++ = b[1];	\
	*d++ = b[1];	\
	*d++ = b[1];	\
	*d++ = a[0];	\
	*d++ = a[0];	\
	*d++ = a[1];	\
	*d++ = a[1];	\
	*d++ = b[0];	\
	*d++ = b[0];	\
	*d++ = b[1];	\
	*d++ = b[1];	\
	a += 2; b += 2; }

#define VQ2TO2(a,b,c,d) { \
	*c++ = *a;	\
	*d++ = *a;	\
	*d++ = *a;	\
	*c++ = *b;	\
	*d++ = *b;	\
	*d++ = *b;	\
	*d++ = *a;	\
	*d++ = *a;	\
	*d++ = *b;	\
	*d++ = *b;	\
	a++; b++; }

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static unsigned short yuv_to_rgb( long y, long u, long v )
{
	long r,g,b,YY = (long)(ROQ_YY_tab[(y)]);

	r = (YY + ROQ_VR_tab[v]) >> 9;
	g = (YY + ROQ_UG_tab[u] + ROQ_VG_tab[v]) >> 8;
	b = (YY + ROQ_UB_tab[u]) >> 9;

	if (r<0)
		r = 0;
	if (g<0)
		g = 0;
	if (b<0)
		b = 0;
	if (r > 31)
		r = 31;
	if (g > 63)
		g = 63;
	if (b > 31)
		b = 31;

	return (unsigned short)((r<<11)+(g<<5)+(b));
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static unsigned int yuv_to_rgb24( long y, long u, long v )
{
	long r,g,b,YY = (long)(ROQ_YY_tab[(y)]);

	r = (YY + ROQ_VR_tab[v]) >> 6;
	g = (YY + ROQ_UG_tab[u] + ROQ_VG_tab[v]) >> 6;
	b = (YY + ROQ_UB_tab[u]) >> 6;

	if (r<0)
		r = 0;
	if (g<0)
		g = 0;
	if (b<0)
		b = 0;
	if (r > 255)
		r = 255;
	if (g > 255)
		g = 255;
	if (b > 255)
		b = 255;

	return LittleLong ((r)|(g<<8)|(b<<16)|(255<<24));
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void decodeCodeBook( byte *input, unsigned int inputLen, unsigned short roq_flags )
{
	long	i, j, two, four;
	unsigned short	*aptr, *bptr, *cptr, *dptr;
	long	y0,y1,y2,y3,cr,cb;
	byte	*bbptr, *baptr, *bcptr, *bdptr;
	union {
		unsigned int *i;
		unsigned short *s;
	} iaptr, ibptr, icptr, idptr;

	if ( !DF3_RoqCodebookFits( roq_flags, inputLen ) ) {
		Com_Printf( S_COLOR_YELLOW "cinematic %s: truncated ROQ_CODEBOOK (%u bytes for flags 0x%04x)\n",
			cinTable[currentHandle].fileName, inputLen, (unsigned int)roq_flags );
		cinTable[currentHandle].status = FMV_EOF;
		return;
	}

	if (!roq_flags) {
		two = four = 256;
	} else {
		two  = roq_flags>>8;
		if (!two) two = 256;
		four = roq_flags&0xff;
	}

	four *= 2;

	bptr = (unsigned short *)vq2;

	if (!cinTable[currentHandle].half) {
		if (!cinTable[currentHandle].smootheddouble) {
//
// normal height
//
			if (cinTable[currentHandle].samplesPerPixel==2) {
				for(i=0;i<two;i++) {
					y0 = (long)*input++;
					y1 = (long)*input++;
					y2 = (long)*input++;
					y3 = (long)*input++;
					cr = (long)*input++;
					cb = (long)*input++;
					*bptr++ = yuv_to_rgb( y0, cr, cb );
					*bptr++ = yuv_to_rgb( y1, cr, cb );
					*bptr++ = yuv_to_rgb( y2, cr, cb );
					*bptr++ = yuv_to_rgb( y3, cr, cb );
				}

				cptr = (unsigned short *)vq4;
				dptr = (unsigned short *)vq8;

				for(i=0;i<four;i++) {
					aptr = (unsigned short *)vq2 + (*input++)*4;
					bptr = (unsigned short *)vq2 + (*input++)*4;
					for(j=0;j<2;j++)
						VQ2TO4(aptr,bptr,cptr,dptr);
				}
			} else if (cinTable[currentHandle].samplesPerPixel==4) {
				ibptr.s = bptr;
				for(i=0;i<two;i++) {
					y0 = (long)*input++;
					y1 = (long)*input++;
					y2 = (long)*input++;
					y3 = (long)*input++;
					cr = (long)*input++;
					cb = (long)*input++;
					*ibptr.i++ = yuv_to_rgb24( y0, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( y1, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( y2, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( y3, cr, cb );
				}

				icptr.s = vq4;
				idptr.s = vq8;

				for(i=0;i<four;i++) {
					iaptr.s = vq2;
					iaptr.i += (*input++)*4;
					ibptr.s = vq2;
					ibptr.i += (*input++)*4;
					for(j=0;j<2;j++)
						VQ2TO4(iaptr.i, ibptr.i, icptr.i, idptr.i);
				}
			} else if (cinTable[currentHandle].samplesPerPixel==1) {
				bbptr = (byte *)bptr;
				for(i=0;i<two;i++) {
					*bbptr++ = cinTable[currentHandle].gray[*input++];
					*bbptr++ = cinTable[currentHandle].gray[*input++];
					*bbptr++ = cinTable[currentHandle].gray[*input++];
					*bbptr++ = cinTable[currentHandle].gray[*input]; input +=3;
				}

				bcptr = (byte *)vq4;
				bdptr = (byte *)vq8;

				for(i=0;i<four;i++) {
					baptr = (byte *)vq2 + (*input++)*4;
					bbptr = (byte *)vq2 + (*input++)*4;
					for(j=0;j<2;j++)
						VQ2TO4(baptr,bbptr,bcptr,bdptr);
				}
			}
		} else {
//
// double height, smoothed
//
			if (cinTable[currentHandle].samplesPerPixel==2) {
				for(i=0;i<two;i++) {
					y0 = (long)*input++;
					y1 = (long)*input++;
					y2 = (long)*input++;
					y3 = (long)*input++;
					cr = (long)*input++;
					cb = (long)*input++;
					*bptr++ = yuv_to_rgb( y0, cr, cb );
					*bptr++ = yuv_to_rgb( y1, cr, cb );
					*bptr++ = yuv_to_rgb( ((y0*3)+y2)/4, cr, cb );
					*bptr++ = yuv_to_rgb( ((y1*3)+y3)/4, cr, cb );
					*bptr++ = yuv_to_rgb( (y0+(y2*3))/4, cr, cb );
					*bptr++ = yuv_to_rgb( (y1+(y3*3))/4, cr, cb );
					*bptr++ = yuv_to_rgb( y2, cr, cb );
					*bptr++ = yuv_to_rgb( y3, cr, cb );
				}

				cptr = (unsigned short *)vq4;
				dptr = (unsigned short *)vq8;

				for(i=0;i<four;i++) {
					aptr = (unsigned short *)vq2 + (*input++)*8;
					bptr = (unsigned short *)vq2 + (*input++)*8;
					for(j=0;j<2;j++) {
						VQ2TO4(aptr,bptr,cptr,dptr);
						VQ2TO4(aptr,bptr,cptr,dptr);
					}
				}
			} else if (cinTable[currentHandle].samplesPerPixel==4) {
				ibptr.s = bptr;
				for(i=0;i<two;i++) {
					y0 = (long)*input++;
					y1 = (long)*input++;
					y2 = (long)*input++;
					y3 = (long)*input++;
					cr = (long)*input++;
					cb = (long)*input++;
					*ibptr.i++ = yuv_to_rgb24( y0, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( y1, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( ((y0*3)+y2)/4, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( ((y1*3)+y3)/4, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( (y0+(y2*3))/4, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( (y1+(y3*3))/4, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( y2, cr, cb );
					*ibptr.i++ = yuv_to_rgb24( y3, cr, cb );
				}

				icptr.s = vq4;
				idptr.s = vq8;

				for(i=0;i<four;i++) {
					iaptr.s = vq2;
					iaptr.i += (*input++)*8;
					ibptr.s = vq2;
					ibptr.i += (*input++)*8;
					for(j=0;j<2;j++) {
						VQ2TO4(iaptr.i, ibptr.i, icptr.i, idptr.i);
						VQ2TO4(iaptr.i, ibptr.i, icptr.i, idptr.i);
					}
				}
			} else if (cinTable[currentHandle].samplesPerPixel==1) {
				bbptr = (byte *)bptr;
				for(i=0;i<two;i++) {
					y0 = (long)*input++;
					y1 = (long)*input++;
					y2 = (long)*input++;
					y3 = (long)*input; input+= 3;
					*bbptr++ = cinTable[currentHandle].gray[y0];
					*bbptr++ = cinTable[currentHandle].gray[y1];
					*bbptr++ = cinTable[currentHandle].gray[((y0*3)+y2)/4];
					*bbptr++ = cinTable[currentHandle].gray[((y1*3)+y3)/4];
					*bbptr++ = cinTable[currentHandle].gray[(y0+(y2*3))/4];
					*bbptr++ = cinTable[currentHandle].gray[(y1+(y3*3))/4];
					*bbptr++ = cinTable[currentHandle].gray[y2];
					*bbptr++ = cinTable[currentHandle].gray[y3];
				}

				bcptr = (byte *)vq4;
				bdptr = (byte *)vq8;

				for(i=0;i<four;i++) {
					baptr = (byte *)vq2 + (*input++)*8;
					bbptr = (byte *)vq2 + (*input++)*8;
					for(j=0;j<2;j++) {
						VQ2TO4(baptr,bbptr,bcptr,bdptr);
						VQ2TO4(baptr,bbptr,bcptr,bdptr);
					}
				}
			}
		}
	} else {
//
// 1/4 screen
//
		if (cinTable[currentHandle].samplesPerPixel==2) {
			for(i=0;i<two;i++) {
				y0 = (long)*input; input+=2;
				y2 = (long)*input; input+=2;
				cr = (long)*input++;
				cb = (long)*input++;
				*bptr++ = yuv_to_rgb( y0, cr, cb );
				*bptr++ = yuv_to_rgb( y2, cr, cb );
			}

			cptr = (unsigned short *)vq4;
			dptr = (unsigned short *)vq8;

			for(i=0;i<four;i++) {
				aptr = (unsigned short *)vq2 + (*input++)*2;
				bptr = (unsigned short *)vq2 + (*input++)*2;
				for(j=0;j<2;j++) {
					VQ2TO2(aptr,bptr,cptr,dptr);
				}
			}
		} else if (cinTable[currentHandle].samplesPerPixel == 1) {
			bbptr = (byte *)bptr;

			for(i=0;i<two;i++) {
				*bbptr++ = cinTable[currentHandle].gray[*input]; input+=2;
				*bbptr++ = cinTable[currentHandle].gray[*input]; input+=4;
			}

			bcptr = (byte *)vq4;
			bdptr = (byte *)vq8;

			for(i=0;i<four;i++) {
				baptr = (byte *)vq2 + (*input++)*2;
				bbptr = (byte *)vq2 + (*input++)*2;
				for(j=0;j<2;j++) {
					VQ2TO2(baptr,bbptr,bcptr,bdptr);
				}
			}
		} else if (cinTable[currentHandle].samplesPerPixel == 4) {
			ibptr.s = bptr;
			for(i=0;i<two;i++) {
				y0 = (long)*input; input+=2;
				y2 = (long)*input; input+=2;
				cr = (long)*input++;
				cb = (long)*input++;
				*ibptr.i++ = yuv_to_rgb24( y0, cr, cb );
				*ibptr.i++ = yuv_to_rgb24( y2, cr, cb );
			}

			icptr.s = vq4;
			idptr.s = vq8;

			for(i=0;i<four;i++) {
				iaptr.s = vq2;
				iaptr.i += (*input++)*2;
				ibptr.s = vq2;
				ibptr.i += (*input++)*2;
				for(j=0;j<2;j++) {
					VQ2TO2(iaptr.i,ibptr.i,icptr.i,idptr.i);
				}
			}
		}
	}
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void recurseQuad( long startX, long startY, long quadSize, long xOff, long yOff )
{
	byte *scroff;
	long bigx, bigy, lowx, lowy, useY;
	long offset;

	offset = cinTable[currentHandle].screenDelta;

	lowx = lowy = 0;
	bigx = cinTable[currentHandle].xsize;
	bigy = cinTable[currentHandle].ysize;

	if (bigx > cinTable[currentHandle].CIN_WIDTH) bigx = cinTable[currentHandle].CIN_WIDTH;
	if (bigy > cinTable[currentHandle].CIN_HEIGHT) bigy = cinTable[currentHandle].CIN_HEIGHT;

	if ( (startX >= lowx) && (startX+quadSize) <= (bigx) && (startY+quadSize) <= (bigy) && (startY >= lowy) && quadSize <= MAXSIZE) {
		useY = startY;
		scroff = cin.linbuf + (useY+((cinTable[currentHandle].CIN_HEIGHT-bigy)>>1)+yOff)*(cinTable[currentHandle].samplesPerLine) + (((startX+xOff))*cinTable[currentHandle].samplesPerPixel);

		cin.qStatus[0][cinTable[currentHandle].onQuad  ] = scroff;
		cin.qStatus[1][cinTable[currentHandle].onQuad++] = scroff+offset;
	}

	if ( quadSize != MINSIZE ) {
		quadSize >>= 1;
		recurseQuad( startX,		  startY		  , quadSize, xOff, yOff );
		recurseQuad( startX+quadSize, startY		  , quadSize, xOff, yOff );
		recurseQuad( startX,		  startY+quadSize , quadSize, xOff, yOff );
		recurseQuad( startX+quadSize, startY+quadSize , quadSize, xOff, yOff );
	}
}


/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void setupQuad( long xOff, long yOff )
{
	long numQuadCels, i,x,y;
	byte *temp;

	if (xOff == cin.oldXOff && yOff == cin.oldYOff && cinTable[currentHandle].ysize == (unsigned)cin.oldysize && cinTable[currentHandle].xsize == (unsigned)cin.oldxsize) {
		return;
	}

	cin.oldXOff = xOff;
	cin.oldYOff = yOff;
	cin.oldysize = cinTable[currentHandle].ysize;
	cin.oldxsize = cinTable[currentHandle].xsize;
/*	Enisform: Not in q3 source
	numQuadCels  = (cinTable[currentHandle].CIN_WIDTH*cinTable[currentHandle].CIN_HEIGHT) / (16);
	numQuadCels += numQuadCels/4 + numQuadCels/16;
	numQuadCels += 64;							  // for overflow
*/

	numQuadCels  = (cinTable[currentHandle].xsize*cinTable[currentHandle].ysize) / (16);
	numQuadCels += numQuadCels/4;
	numQuadCels += 64;							  // for overflow

	cinTable[currentHandle].onQuad = 0;

	for(y=0;y<(long)cinTable[currentHandle].ysize;y+=16)
		for(x=0;x<(long)cinTable[currentHandle].xsize;x+=16)
			recurseQuad( x, y, 16, xOff, yOff );

	temp = nullptr;

	for(i=(numQuadCels-64);i<numQuadCels;i++) {
		cin.qStatus[0][i] = temp;			  // eoq
		cin.qStatus[1][i] = temp;			  // eoq
	}
}


/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static qboolean readQuadInfo( byte *qData )
{
	unsigned int	xsize, ysize;

	if (currentHandle < 0) return qfalse;

	xsize = qData[0]+qData[1]*256;
	ysize = qData[2]+qData[3]*256;

	// THE FRAME SIZE IS A NUMBER OUT OF THE FILE AND THE BUFFERS ARE FIXED.
	if ( !DF3_RoqQuadFits( xsize, ysize,
			(unsigned long long)cinTable[currentHandle].samplesPerPixel,
			(unsigned long long)sizeof( cin.linbuf ),
			(unsigned long long)ARRAY_LEN( cin.qStatus[0] ) ) ) {
		Com_Printf( S_COLOR_YELLOW "cinematic %s: a frame of %ux%u does not fit the "
			"player's buffers, so it is not played\n",
			cinTable[currentHandle].fileName, xsize, ysize );
		return qfalse;
	}

	cinTable[currentHandle].xsize    = xsize;
	cinTable[currentHandle].ysize    = ysize;
	cinTable[currentHandle].maxsize  = qData[4]+qData[5]*256;
	cinTable[currentHandle].minsize  = qData[6]+qData[7]*256;

	cinTable[currentHandle].CIN_HEIGHT = cinTable[currentHandle].ysize;
	cinTable[currentHandle].CIN_WIDTH  = cinTable[currentHandle].xsize;

	cinTable[currentHandle].samplesPerLine = cinTable[currentHandle].CIN_WIDTH*cinTable[currentHandle].samplesPerPixel;
	cinTable[currentHandle].screenDelta = cinTable[currentHandle].CIN_HEIGHT*cinTable[currentHandle].samplesPerLine;

	cinTable[currentHandle].half = qfalse;
	cinTable[currentHandle].smootheddouble = qfalse;

	cinTable[currentHandle].VQ0 = cinTable[currentHandle].VQNormal;
	cinTable[currentHandle].VQ1 = cinTable[currentHandle].VQBuffer;

	cinTable[currentHandle].t[0] = cinTable[currentHandle].screenDelta;
	cinTable[currentHandle].t[1] = -cinTable[currentHandle].screenDelta;

	cinTable[currentHandle].drawX = cinTable[currentHandle].CIN_WIDTH;
	cinTable[currentHandle].drawY = cinTable[currentHandle].CIN_HEIGHT;
	// jic the card sucks
	if ( cls.glconfig.maxTextureSize <= 256) {
        if (cinTable[currentHandle].drawX>256) {
            cinTable[currentHandle].drawX = 256;
        }
        if (cinTable[currentHandle].drawY>256) {
            cinTable[currentHandle].drawY = 256;
        }
		if (cinTable[currentHandle].CIN_WIDTH != 256 || cinTable[currentHandle].CIN_HEIGHT != 256) {
			Com_Printf("HACK: approxmimating cinematic for Rage Pro or Voodoo\n");
		}
	}

	return qtrue;
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void RoQPrepMcomp( long xoff, long yoff )
{
	long i, j, x, y, temp, temp2;

	i=cinTable[currentHandle].samplesPerLine; j=cinTable[currentHandle].samplesPerPixel;
	if ( cinTable[currentHandle].xsize == (cinTable[currentHandle].ysize*4) && !cinTable[currentHandle].half ) { j = j+j; i = i+i; }

	for(y=0;y<16;y++) {
		temp2 = (y+yoff-8)*i;
		for(x=0;x<16;x++) {
			temp = (x+xoff-8)*j;
			cin.mcomp[(x*16)+y] = cinTable[currentHandle].normalBuffer0-(temp2+temp);
		}
	}
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void initRoQ( void )
{
	if (currentHandle < 0) return;

	cinTable[currentHandle].VQNormal = (void (*)(byte *, void *, unsigned int))blitVQQuad32fs;
	cinTable[currentHandle].VQBuffer = (void (*)(byte *, void *, unsigned int))blitVQQuad32fs;
	cinTable[currentHandle].samplesPerPixel = 4;
	ROQ_GenYUVTables();
	RllSetupTable();
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/
/*
static byte* RoQFetchInterlaced( byte *source ) {
	int x, *src, *dst;

	if (currentHandle < 0) return NULL;

	src = (int *)source;
	dst = (int *)cinTable[currentHandle].buf2;

	for(x=0;x<256*256;x++) {
		*dst = *src;
		dst++; src += 2;
	}
	return cinTable[currentHandle].buf2;
}
*/
static void RoQReset( void ) {

	if (currentHandle < 0) return;

	FS_FCloseFile( cinTable[currentHandle].iFile );
	FS_FOpenFileRead (cinTable[currentHandle].fileName, &cinTable[currentHandle].iFile, qtrue);
	// let the background thread start reading ahead
	FS_Read (cin.file, 16, cinTable[currentHandle].iFile);
	if ( !RoQ_init() ) {
		cinTable[currentHandle].status = FMV_EOF;
		return;
	}
	cinTable[currentHandle].status = FMV_LOOPED;
}

// THE CLOCK A CINEMATIC PLAYS BY - DET-03.
static int64_t CIN_Now( void )
{
	return cls.realtime;
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void RoQInterrupt(void)
{
	byte				*framedata;
        short		sbuf[32768];
        int		ssize;

	if (currentHandle < 0) return;

	// EIGHT BYTES MORE THAN THE CHUNK, into a buffer of exactly 65536.
	//
	// The guard further down this function is `> 65536` and this read asks for
	// RoQFrameSize + 8, so a chunk of exactly 65536 passed the guard and wrote
	// 65544 bytes into a 65536-byte region - measured, WRITE of size 65544, 0
	// bytes after the end. Wrong by precisely the chunk header it carries.
	if ( !DF3_RoqFrameFits( cinTable[currentHandle].RoQFrameSize, sizeof( cin.file ) ) ) {
		Com_Printf( S_COLOR_YELLOW "cinematic %s: a chunk of %u byte(s) does not fit the "
			"player's %u-byte buffer, so it stops here\n",
			cinTable[currentHandle].fileName,
			(unsigned int)cinTable[currentHandle].RoQFrameSize,
			(unsigned int)sizeof( cin.file ) );
		cinTable[currentHandle].status = FMV_EOF;
		return;
	}

	const int readBytes = FS_Read( cin.file, cinTable[currentHandle].RoQFrameSize+8, cinTable[currentHandle].iFile );
	if ( cinTable[currentHandle].RoQPlayed >= cinTable[currentHandle].ROQSize ) {
		if (cinTable[currentHandle].holdAtEnd==qfalse) {
			if (cinTable[currentHandle].looping) {
				RoQReset();
			} else {
				cinTable[currentHandle].status = FMV_EOF;
			}
		} else {
			cinTable[currentHandle].status = FMV_IDLE;
		}
		return;
	}

	const byte * const chunkEnd = cin.file + ( ( readBytes > 0 && (size_t)readBytes <= sizeof( cin.file ) ) ? (size_t)readBytes : 0 );
	framedata = cin.file;
//
// new frame is ready
//
redump:
	{
		const unsigned int availBytes = ( framedata >= cin.file && framedata <= chunkEnd )
			? (unsigned int)( chunkEnd - framedata ) : 0u;
		const unsigned int payloadLen = ( cinTable[currentHandle].RoQFrameSize < availBytes )
			? cinTable[currentHandle].RoQFrameSize : availBytes;

	switch(cinTable[currentHandle].roq_id)
	{
		case	ROQ_QUAD_VQ:
			if ( cinTable[currentHandle].numQuads < 0
				|| !cinTable[currentHandle].VQ0
				|| !cinTable[currentHandle].VQ1
				|| !cin.qStatus[0][0]
				|| !cin.qStatus[1][0] ) {
				Com_Printf( S_COLOR_YELLOW "cinematic %s: ROQ_QUAD_VQ before ROQ_QUAD_INFO, stopping\n",
					cinTable[currentHandle].fileName );
				cinTable[currentHandle].status = FMV_EOF;
				return;
			}
			if ((cinTable[currentHandle].numQuads&1)) {
				cinTable[currentHandle].normalBuffer0 = cinTable[currentHandle].t[1];
				RoQPrepMcomp( cinTable[currentHandle].roqF0, cinTable[currentHandle].roqF1 );
				cinTable[currentHandle].VQ1( (byte *)cin.qStatus[1], framedata, payloadLen );
				cinTable[currentHandle].buf = 	cin.linbuf + cinTable[currentHandle].screenDelta;
			} else {
				cinTable[currentHandle].normalBuffer0 = cinTable[currentHandle].t[0];
				RoQPrepMcomp( cinTable[currentHandle].roqF0, cinTable[currentHandle].roqF1 );
				cinTable[currentHandle].VQ0( (byte *)cin.qStatus[0], framedata, payloadLen );
				cinTable[currentHandle].buf = 	cin.linbuf;
			}
			if (cinTable[currentHandle].numQuads == 0) {		// first frame
				Com_Memcpy(cin.linbuf+cinTable[currentHandle].screenDelta, cin.linbuf, cinTable[currentHandle].samplesPerLine*cinTable[currentHandle].ysize);
			}
			cinTable[currentHandle].numQuads++;
			cinTable[currentHandle].dirty = qtrue;
			break;
		case	ROQ_CODEBOOK:
			decodeCodeBook( framedata, payloadLen, (unsigned short)cinTable[currentHandle].roq_flags );
			break;
		case	ZA_SOUND_MONO:
			if (!cinTable[currentHandle].silent && !cinTable[currentHandle].decoupledAudio) {
				if ( !DF3_RoqAudioFits( payloadLen, 0, sizeof( sbuf ) / sizeof( sbuf[0] ) ) ) {
					Com_Printf( S_COLOR_YELLOW "cinematic %s: mono audio chunk (%u bytes) exceeds sbuf, skipping\n",
						cinTable[currentHandle].fileName, payloadLen );
					break;
				}
				ssize = RllDecodeMonoToStereo( framedata, sbuf, payloadLen, 0, (unsigned short)cinTable[currentHandle].roq_flags);
				S_RawSamples( ssize, 22050, 2, 2, (byte *)sbuf, s_volume->value, qtrue );
			}
			break;
		case	ZA_SOUND_STEREO:
			if (!cinTable[currentHandle].silent && !cinTable[currentHandle].decoupledAudio) {
				if ( !DF3_RoqAudioFits( payloadLen, 1, sizeof( sbuf ) / sizeof( sbuf[0] ) ) ) {
					Com_Printf( S_COLOR_YELLOW "cinematic %s: stereo audio chunk (%u bytes) exceeds sbuf, skipping\n",
						cinTable[currentHandle].fileName, payloadLen );
					break;
				}
				if (cinTable[currentHandle].numQuads == -1) {
					S_Update();
					S_RawReset();
				}
				ssize = RllDecodeStereoToStereo( framedata, sbuf, payloadLen, 0, (unsigned short)cinTable[currentHandle].roq_flags);
				S_RawSamples( ssize, 22050, 2, 2, (byte *)sbuf, s_volume->value, qtrue );
			}
			break;
		case	ROQ_QUAD_INFO:
			if (cinTable[currentHandle].numQuads == -1) {
				if ( payloadLen < 8 || !readQuadInfo( framedata ) ) {
					cinTable[currentHandle].status = FMV_EOF;
					return;
				}
				setupQuad( 0, 0 );
				cinTable[currentHandle].startTime = cinTable[currentHandle].lastTime = CIN_Now();
			}
			if (cinTable[currentHandle].numQuads != 1) cinTable[currentHandle].numQuads = 0;
			break;
		case	ROQ_PACKET:
			cinTable[currentHandle].inMemory = (qboolean)cinTable[currentHandle].roq_flags;
			cinTable[currentHandle].RoQFrameSize = 0;           // for header
			break;
		case	ROQ_QUAD_HANG:
			cinTable[currentHandle].RoQFrameSize = 0;
			break;
		case	ROQ_QUAD_JPEG:
			break;
		default:
			cinTable[currentHandle].status = FMV_EOF;
			break;
	}
	}
//
// read in next frame data
//
	if ( cinTable[currentHandle].RoQPlayed >= cinTable[currentHandle].ROQSize ) {
		if (cinTable[currentHandle].holdAtEnd==qfalse) {
			if (cinTable[currentHandle].looping) {
				RoQReset();
			} else {
				cinTable[currentHandle].status = FMV_EOF;
			}
		} else {
			cinTable[currentHandle].status = FMV_IDLE;
		}
		return;
	}

	if ( framedata < cin.file || framedata > chunkEnd
		|| (size_t)( chunkEnd - framedata ) < (size_t)cinTable[currentHandle].RoQFrameSize + 8u ) {
		cinTable[currentHandle].status = FMV_EOF;
		return;
	}
	framedata		 += cinTable[currentHandle].RoQFrameSize;
	cinTable[currentHandle].roq_id		 = framedata[0] + framedata[1]*256;
	cinTable[currentHandle].RoQFrameSize = framedata[2] + framedata[3]*256 + framedata[4]*65536;
	cinTable[currentHandle].roq_flags	 = framedata[6] + framedata[7]*256;
	cinTable[currentHandle].roqF0		 = (signed char)framedata[7];
	cinTable[currentHandle].roqF1		 = (signed char)framedata[6];

	if (!DF3_RoqFrameFits( cinTable[currentHandle].RoQFrameSize, sizeof( cin.file ) )
		||cinTable[currentHandle].roq_id==0x1084) {
		Com_DPrintf("roq_size>65536||roq_id==0x1084\n");
		cinTable[currentHandle].status = FMV_EOF;
		if (cinTable[currentHandle].looping) {
			RoQReset();
		}
		return;
	}
	if (cinTable[currentHandle].inMemory && (cinTable[currentHandle].status != FMV_EOF))
	{
		cinTable[currentHandle].inMemory = (qboolean)(((int)cinTable[currentHandle].inMemory)-1);
		framedata += 8;
		if ( framedata > chunkEnd || (size_t)( chunkEnd - framedata ) < (size_t)cinTable[currentHandle].RoQFrameSize ) {
			cinTable[currentHandle].status = FMV_EOF;
			return;
		}
		goto redump;
	}
//
// one more frame hits the dust
//
//	assert(cinTable[currentHandle].RoQFrameSize <= 65536);
//	r = FS_Read( cin.file, cinTable[currentHandle].RoQFrameSize+8, cinTable[currentHandle].iFile );
	cinTable[currentHandle].RoQPlayed	+= cinTable[currentHandle].RoQFrameSize+8;
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static qboolean RoQ_init( void )
{

	cinTable[currentHandle].startTime = cinTable[currentHandle].lastTime = CIN_Now();

	cinTable[currentHandle].RoQPlayed = 24;

/*	get frame rate */
	cinTable[currentHandle].roqFPS	 = cin.file[ 6] + cin.file[ 7]*256;

	if (!cinTable[currentHandle].roqFPS) cinTable[currentHandle].roqFPS = 30;


	cinTable[currentHandle].numQuads = -1;

	cinTable[currentHandle].roq_id		= cin.file[ 8] + cin.file[ 9]*256;
	cinTable[currentHandle].RoQFrameSize	= cin.file[10] + cin.file[11]*256 + cin.file[12]*65536;
	cinTable[currentHandle].roq_flags	= cin.file[14] + cin.file[15]*256;

	// AND THE ANSWER IS CARRIED OUT OF HERE, which is the whole of this change.
	if (!cinTable[currentHandle].RoQFrameSize
		|| !DF3_RoqFrameFits( cinTable[currentHandle].RoQFrameSize, sizeof( cin.file ) )) {
		Com_Printf( S_COLOR_YELLOW "cinematic %s: its first chunk is %u byte(s), which this "
			"player cannot hold, so it is not played\n",
			cinTable[currentHandle].fileName,
			(unsigned int)cinTable[currentHandle].RoQFrameSize );
		return qfalse;
	}

	if (cinTable[currentHandle].hSFX)
	{
		S_StartLocalSound(cinTable[currentHandle].hSFX, CHAN_AUTO);
	}

	return qtrue;
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void CIN_TeardownTimelineAndStems( cin_cache &c )
{
	if ( c.decoupledAudio ) {
		S_CinAudioStop();
		c.decoupledAudio = qfalse;
	}
	if ( c.timeline ) {
		if ( c.timeline->HasActiveSubtitle() ) {
			CL_RmlSetSubtitle( "", "", qfalse );
		}
		delete c.timeline;
		c.timeline = nullptr;
	}
}

static bool CIN_LoadTimelineFile( const char *videoPath, const df3MovieDesc_t *movie, df3::cin::Timeline &out )
{
	char candidate[MAX_OSPATH];
	if ( movie && movie->timeline[0] ) {
		Q_strncpyz( candidate, movie->timeline, sizeof( candidate ) );
	} else if ( videoPath && videoPath[0] ) {
		COM_StripExtension( videoPath, candidate, sizeof( candidate ) );
		Q_strcat( candidate, sizeof( candidate ), ".dfscript" );
	} else {
		return false;
	}

	void *rawBuf = nullptr;
	const int len = FS_ReadFile( candidate, &rawBuf );
	if ( len <= 0 || !rawBuf ) {
		return false;
	}

	std::string text( static_cast<const char *>( rawBuf ), static_cast<size_t>( len ) );
	FS_FreeFile( rawBuf );

	std::string err;
	if ( !df3::cin::ParseTimeline( text.c_str(), candidate, out, err ) ) {
		Com_Printf( S_COLOR_YELLOW "CIN-16: bad timeline %s: %s\n", candidate, err.c_str() );
		return false;
	}
	Com_DPrintf( "CIN-16: loaded timeline %s (%zu cue(s))\n", candidate, out.cues.size() );
	return true;
}

static int64_t CIN_ComputeMovieTimeUs( cin_cache &c, int64_t nowUs )
{
	if ( c.decoupledAudio ) {
		const int64_t audioUs = S_CinAudioGetTimeUs();
		if ( audioUs >= 0 ) {
			// Audio is master clock: anchor startTime continuously so if audio
			// finishes before video, wall clock continues without a discontinuity.
			c.startTime = nowUs - audioUs;
			return audioUs;
		}
	}
	return ( nowUs >= c.startTime ) ? ( nowUs - c.startTime ) : 0;
}

static void CIN_AdvanceTimeline( cin_cache &c, int64_t movieTimeUs )
{
	if ( !c.timeline || !c.timeline->HasTimeline() ) {
		return;
	}
	c.timeline->Advance(
		movieTimeUs,
		[&]( const df3::cin::Cue &cue ) {
			if ( c.silent || cue.sound.empty() ) {
				return;
			}
			const int chan = ( cue.channel == df3::cin::CueChannel::Voice )
				? static_cast<int>( CHAN_VOICE_GLOBAL )
				: static_cast<int>( CHAN_AUTO );
			const sfxHandle_t sfx = S_RegisterSound( cue.sound.c_str() );
			if ( sfx ) {
				S_StartLocalSound( sfx, chan );
			}
		},
		[&]( const std::string &speaker, const std::string &text ) {
			if ( text.empty() ) {
				CL_RmlSetSubtitle( "", "", qfalse );
				return;
			}
			if ( Cvar_VariableIntegerValue( "g_subtitles" ) == 0 ) {
				return;
			}
			const char *resolvedText = SE_GetStringOrKey( text.c_str() );
			const char *resolvedSpeaker = speaker.empty() ? "" : SE_GetStringOrKey( speaker.c_str() );
			CL_RmlSetSubtitle( resolvedSpeaker, resolvedText, qtrue );
		} );
}

static void RoQShutdown( void ) {
	const char *s;

	if (!cinTable[currentHandle].buf) {
		if (cinTable[currentHandle].iFile) {
//			assert( 0 && "ROQ handle leak-prevention WAS needed!");
			FS_FCloseFile( cinTable[currentHandle].iFile );
			cinTable[currentHandle].iFile = 0;
			if (cinTable[currentHandle].hSFX) {
				S_CIN_StopSound( cinTable[currentHandle].hSFX );
			}
		}
		CIN_TeardownTimelineAndStems( cinTable[currentHandle] );
		return;
	}

	if (cinTable[currentHandle].status == FMV_IDLE) {
		CIN_TeardownTimelineAndStems( cinTable[currentHandle] );
		return;
	}

	Com_DPrintf("finished cinematic\n");
	cinTable[currentHandle].status = FMV_IDLE;

	if (cinTable[currentHandle].iFile) {
		FS_FCloseFile( cinTable[currentHandle].iFile );
		cinTable[currentHandle].iFile = 0;
		if (cinTable[currentHandle].hSFX) {
			S_CIN_StopSound( cinTable[currentHandle].hSFX );
		}
	}
	CIN_TeardownTimelineAndStems( cinTable[currentHandle] );

	if (cinTable[currentHandle].alterGameState) {
		cls.state = CA_DISCONNECTED;
		// we can't just do a vstr nextmap, because
		// if we are aborting the intro cinematic with
		// a devmap command, nextmap would be valid by
		// the time it was referenced
		s = Cvar_VariableString( "nextmap" );
		if ( s[0] ) {
			Cbuf_ExecuteText( EXEC_APPEND, va("%s\n", s) );
			Cvar_Set( "nextmap", "" );
		}
		CL_handle = -1;
	}
	cinTable[currentHandle].fileName[0] = 0;
	currentHandle = -1;
}

/*
==================
CIN_StopCinematic
==================
*/

static void CIN_SourceAudioCallback( const int16_t *samples, int numFrames,
	int sampleRate, int channels, void *user )
{
	const cin_cache *cin = static_cast<const cin_cache *>( user );
	if ( cin && cin->silent ) {
		return;
	}
	if ( samples && numFrames > 0 && sampleRate > 0 && channels > 0 ) {
		const float vol = s_volume ? s_volume->value : 1.0f;
		S_RawSamples( numFrames, sampleRate, 2, channels, (const byte *)samples, vol, qfalse );
	}
}

// Resolve extensionless video paths preferring .webm (DF-Shared-AV-Spec) over .roq.
static void CIN_ResolveVideoPath( const char *arg, char *out, size_t outSize )
{
	if ( strstr( arg, "/" ) == nullptr && strstr( arg, "\\" ) == nullptr ) {
		Com_sprintf( out, (int)outSize, "video/%s", arg );
	} else {
		Com_sprintf( out, (int)outSize, "%s", arg );
	}

	const char *ext = COM_GetExtension( out );
	if ( ext && ext[0] ) {
		return;
	}

	char webmCandidate[MAX_OSPATH];
	Com_sprintf( webmCandidate, sizeof( webmCandidate ), "%s.webm", out );
	if ( FS_ReadFile( webmCandidate, nullptr ) > 0 ) {
		Q_strncpyz( out, webmCandidate, (int)outSize );
		return;
	}

	COM_DefaultExtension( out, (int)outSize, ".roq" );
}

static void CIN_ShutdownSource( int handle )
{
	if ( handle < 0 || handle >= MAX_VIDEO_HANDLES ) {
		return;
	}
	cin_cache &c = cinTable[handle];
	delete c.source;
	c.source = nullptr;
	c.buf = nullptr;
	if ( c.iFile ) {
		FS_FCloseFile( c.iFile );
		c.iFile = 0;
	}
	if ( c.hSFX ) {
		S_CIN_StopSound( c.hSFX );
		c.hSFX = 0;
	}
	CIN_TeardownTimelineAndStems( c );
	c.status = FMV_EOF;
	if ( c.alterGameState ) {
		cls.state = CA_DISCONNECTED;
		const char *s = Cvar_VariableString( "nextmap" );
		if ( s[0] ) {
			Cbuf_ExecuteText( EXEC_APPEND, va( "%s\n", s ) );
			Cvar_Set( "nextmap", "" );
		}
		CL_handle = -1;
	}
	c.fileName[0] = 0;
	if ( currentHandle == handle ) {
		currentHandle = -1;
	}
}

e_status CIN_StopCinematic(int handle) {

	if (handle < 0 || handle>= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF) return FMV_EOF;
	currentHandle = handle;

	Com_DPrintf("trFMV::stop(), closing %s\n", cinTable[currentHandle].fileName);

	if ( cinTable[handle].source ) {
		if ( cinTable[handle].alterGameState && cls.state != CA_CINEMATIC ) {
			return cinTable[handle].status;
		}
		CIN_ShutdownSource( handle );
		return FMV_EOF;
	}

	if (!cinTable[currentHandle].buf) {
		if (cinTable[currentHandle].iFile) {
//			assert( 0 && "ROQ handle leak-prevention WAS needed!");
			FS_FCloseFile( cinTable[currentHandle].iFile );
			cinTable[currentHandle].iFile = 0;
			cinTable[currentHandle].fileName[0] = 0;
			if (cinTable[currentHandle].hSFX) {
				S_CIN_StopSound( cinTable[currentHandle].hSFX );
			}
		}
		return FMV_EOF;
	}

	if (cinTable[currentHandle].alterGameState) {
		if ( cls.state != CA_CINEMATIC ) {
			return cinTable[currentHandle].status;
		}
	}
	cinTable[currentHandle].status = FMV_EOF;
	RoQShutdown();

	return FMV_EOF;
}

/*
==================
SCR_RunCinematic

Fetch and decompress the pending frame
==================
*/


e_status CIN_RunCinematic (int handle)
{
	int64_t	start = 0;
	int64_t	thisTime = 0;

	if (handle < 0 || handle>= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF) return FMV_EOF;

	// CIN-06/07: pluggable frame-source playback path (WebM/VP9/Vorbis).
	if ( cinTable[handle].source ) {
		cin_cache &c = cinTable[handle];
		if ( c.playonwalls < -1 ) {
			return c.status;
		}
		if ( c.alterGameState && cls.state != CA_CINEMATIC ) {
			return c.status;
		}
		if ( c.status == FMV_IDLE ) {
			return c.status;
		}

		thisTime = CIN_Now();
		if ( c.shader && std::llabs( thisTime - c.lastTime ) > 100LL * DF3_USEC_PER_MSEC ) {
			c.startTime += thisTime - c.lastTime;
		}
		c.lastTime = thisTime;

		const int64_t movieTimeUs = CIN_ComputeMovieTimeUs( c, thisTime );
		bool updated = false;
		const df3::video::StepResult st = c.source->Step(
			movieTimeUs,
			( c.silent || c.decoupledAudio ) ? nullptr : CIN_SourceAudioCallback,
			&c,
			&updated );

		CIN_AdvanceTimeline( c, movieTimeUs );

		if ( updated ) {
			df3::video::Frame frame = {};
			if ( c.source->GetCurrentFrame( &frame ) && frame.rgba ) {
				c.buf = const_cast<byte *>( frame.rgba );
				c.CIN_WIDTH = (int)frame.width;
				c.CIN_HEIGHT = (int)frame.height;
				c.drawX = (long)frame.width;
				c.drawY = (long)frame.height;
				c.dirty = qtrue;
			}
			if ( c.holdAtStart && c.buf != nullptr ) {
				c.status = FMV_IDLE;
				return c.status;
			}
		}

		if ( st == df3::video::StepResult::End ) {
			if ( c.holdAtEnd ) {
				c.status = FMV_IDLE;
			} else if ( c.looping && c.source->Reset() ) {
				c.startTime = thisTime;
				if ( c.timeline ) {
					if ( c.timeline->HasActiveSubtitle() ) {
						CL_RmlSetSubtitle( "", "", qfalse );
					}
					c.timeline->Reset();
				}
				c.status = FMV_PLAY;
			} else {
				CIN_ShutdownSource( handle );
				return FMV_EOF;
			}
		} else if ( st == df3::video::StepResult::Error ) {
			Com_Printf( S_COLOR_YELLOW "trFMV: frame source error on %s\n", c.fileName );
			CIN_ShutdownSource( handle );
			return FMV_EOF;
		}

		return c.status;
	}

	if (cin.currentHandle != handle) {
		currentHandle = handle;
		cin.currentHandle = currentHandle;
		cinTable[currentHandle].status = FMV_EOF;
		RoQReset();
	}

	if (cinTable[handle].playonwalls < -1)
	{
		return cinTable[handle].status;
	}

	currentHandle = handle;

	if (cinTable[currentHandle].alterGameState) {
		if ( cls.state != CA_CINEMATIC ) {
			return cinTable[currentHandle].status;
		}
	}

	if (cinTable[currentHandle].status == FMV_IDLE) {
		return cinTable[currentHandle].status;
	}

	thisTime = CIN_Now();
	if (cinTable[currentHandle].shader && std::llabs(thisTime - cinTable[currentHandle].lastTime) > 100LL * DF3_USEC_PER_MSEC) {
		cinTable[currentHandle].startTime += thisTime - cinTable[currentHandle].lastTime;
	}
	const int64_t roqTimeUs = CIN_ComputeMovieTimeUs( cinTable[currentHandle], thisTime );
	cinTable[currentHandle].tfps = (long)((roqTimeUs * (int64_t)cinTable[currentHandle].roqFPS) / DF3_USEC_PER_SEC);
	CIN_AdvanceTimeline( cinTable[currentHandle], roqTimeUs );

	start = cinTable[currentHandle].startTime;
	while( ( cinTable[currentHandle].tfps > cinTable[currentHandle].numQuads
			 || cinTable[currentHandle].buf == nullptr )
		&& (cinTable[currentHandle].status == FMV_PLAY) )
	{
		RoQInterrupt();
		if (start != cinTable[currentHandle].startTime) {
		  const int64_t nextUs = CIN_ComputeMovieTimeUs( cinTable[currentHandle], CIN_Now() );
		  cinTable[currentHandle].tfps = (long)((nextUs * (int64_t)cinTable[currentHandle].roqFPS) / DF3_USEC_PER_SEC);
			start = cinTable[currentHandle].startTime;
		}
		// UI-84: CIN_holdFirst decodes and holds frame 0 (starfield backdrop)
		// in FMV_IDLE while the RmlUi crawl screen animates over it.
		if ( cinTable[currentHandle].holdAtStart && cinTable[currentHandle].buf != nullptr ) {
			cinTable[currentHandle].status = FMV_IDLE;
			break;
		}
	}

	cinTable[currentHandle].lastTime = thisTime;

	if (cinTable[currentHandle].status == FMV_LOOPED) {
		cinTable[currentHandle].status = FMV_PLAY;
	}

	if (cinTable[currentHandle].status == FMV_EOF) {
	  if (cinTable[currentHandle].looping) {
		if ( cinTable[currentHandle].timeline ) {
			if ( cinTable[currentHandle].timeline->HasActiveSubtitle() ) {
				CL_RmlSetSubtitle( "", "", qfalse );
			}
			cinTable[currentHandle].timeline->Reset();
		}
		RoQReset();
	  } else {
		RoQShutdown();
		return FMV_EOF;
	  }
	}

	return cinTable[handle].status;
}

// These two used to be declared here by hand, because the header that had
// them was the menu system's private one and this file could not have it.
// They are in ui_public.h now, which client_ui.h at the top of this file
// already includes.

/*
==================
CL_PlayCinematic

==================
*/
static int CIN_PlayCinematicEx( const char *arg, int x, int y, int w, int h,
	int systemBits, const char *psAudioFile, const df3MovieDesc_t *movieDesc )
{
	unsigned short RoQID;
	char	name[MAX_OSPATH];
	int		i;

	CIN_ResolveVideoPath( arg, name, sizeof( name ) );

	if (!(systemBits & CIN_system)) {
		for ( i = 0 ; i < MAX_VIDEO_HANDLES ; i++ ) {
			if (!strcmp(cinTable[i].fileName, name) ) {
				return i;
			}
		}
	}

	Com_DPrintf("CIN_PlayCinematic( %s )\n", arg);

	{
		qboolean hasOtherActive = qfalse;
		for ( i = 0; i < MAX_VIDEO_HANDLES; i++ ) {
			if ( cinTable[i].fileName[0] ) {
				hasOtherActive = qtrue;
				break;
			}
		}
		if ( !hasOtherActive ) {
			memset( &cin, 0, sizeof( cinematics_t ) );
		}
	}
	currentHandle = CIN_HandleForVideo();

	cin.currentHandle = currentHandle;

	Q_strncpyz(cinTable[currentHandle].fileName, name, MAX_OSPATH);

	cinTable[currentHandle].ROQSize = 0;
	cinTable[currentHandle].ROQSize = FS_FOpenFileRead (cinTable[currentHandle].fileName, &cinTable[currentHandle].iFile, qtrue);

	if (cinTable[currentHandle].ROQSize<=0) {
		Com_Printf(S_COLOR_RED"ERROR: playCinematic: %s not found!\n", arg);
		if ( cinTable[currentHandle].iFile ) {
			FS_FCloseFile( cinTable[currentHandle].iFile );
			cinTable[currentHandle].iFile = 0;
		}
		cinTable[currentHandle].fileName[0] = 0;
		return -1;
	}

	CIN_SetExtents(currentHandle, x, y, w, h);
	CIN_SetLooping(currentHandle, (qboolean)((systemBits & CIN_loop) != 0));

	cinTable[currentHandle].CIN_HEIGHT = DEFAULT_CIN_HEIGHT;
	cinTable[currentHandle].CIN_WIDTH  =  DEFAULT_CIN_WIDTH;
	cinTable[currentHandle].holdAtEnd = (qboolean)((systemBits & CIN_hold) != 0);
	cinTable[currentHandle].holdAtStart = (qboolean)((systemBits & CIN_holdFirst) != 0);
	cinTable[currentHandle].alterGameState = (qboolean)((systemBits & CIN_system) != 0);
	cinTable[currentHandle].playonwalls = 1;
	cinTable[currentHandle].silent = (qboolean)((systemBits & CIN_silent) != 0);
	cinTable[currentHandle].shader = (qboolean)((systemBits & CIN_shader) != 0);
	cinTable[currentHandle].decoupledAudio = qfalse;
	cinTable[currentHandle].timeline = nullptr;

	// CIN-16: Load optional companion .dfscript timeline and resolve decoupled stems.
	df3::cin::Timeline parsedTimeline;
	const bool hasTimeline = CIN_LoadTimelineFile( name, movieDesc, parsedTimeline );
	std::string stemMusic = ( movieDesc && movieDesc->audioMusic[0] ) ? movieDesc->audioMusic : parsedTimeline.audio.music;
	std::string stemSfx   = ( movieDesc && movieDesc->audioSfx[0] )   ? movieDesc->audioSfx   : parsedTimeline.audio.sfx;
	std::string stemVoice = ( movieDesc && movieDesc->audioVoice[0] ) ? movieDesc->audioVoice : parsedTimeline.audio.voice;
	const bool hasDecoupledStems = !stemMusic.empty() || !stemSfx.empty() || !stemVoice.empty();

	if (psAudioFile && !hasDecoupledStems)
	{
		cinTable[currentHandle].hSFX = S_RegisterSound(psAudioFile);
	}
	else
	{
		cinTable[currentHandle].hSFX = 0;
	}

	if (cinTable[currentHandle].alterGameState)
	{
		// close the menu
		Con_Close();

		// A video that replaces the game replaces whatever screen was up. The
		// document is named by a cvar, so putting it away is clearing the name.
		if (cls.uiStarted)
		{
			Cvar_Set( "cl_rmlMenu", "" );
		}
	}
	else
	{
		cinTable[currentHandle].playonwalls = cl_inGameVideo->integer;
	}

	// THE POINTER IS NOT PART OF THE FILM, and it is the interface's own.

	// CIN-06/07: probe WebM (EBML magic 0x1A 0x45 0xDF 0xA3) through IFrameSource before RoQ.
	{
		byte probe[16] = {};
		const int got = FS_Read( probe, sizeof( probe ), cinTable[currentHandle].iFile );
		const bool isWebm = ( got >= 4 && probe[0] == 0x1Au && probe[1] == 0x45u && probe[2] == 0xDFu && probe[3] == 0xA3u );
		if ( isWebm ) {
			const long totalSize = cinTable[currentHandle].ROQSize;
			std::vector<uint8_t> bytes( (size_t)totalSize );
			std::memcpy( bytes.data(), probe, (size_t)got );
			if ( totalSize > got ) {
				FS_Read( bytes.data() + got, (int)( totalSize - got ), cinTable[currentHandle].iFile );
			}
			FS_FCloseFile( cinTable[currentHandle].iFile );
			cinTable[currentHandle].iFile = 0;

			std::string err;
			const df3::video::SourceOpener openers[1] = { df3::video::WebmSourceOpener() };
			std::unique_ptr<df3::video::IFrameSource> src =
				df3::video::OpenFromBytes( openers, 1, std::move( bytes ), err );
			if ( !src ) {
				Com_Printf( S_COLOR_RED "ERROR: playCinematic: %s: %s\n", name, err.c_str() );
				cinTable[currentHandle].fileName[0] = 0;
				cinTable[currentHandle].status = FMV_EOF;
				return -1;
			}

			const df3::video::Info &info = src->GetInfo();
			cinTable[currentHandle].source = src.release();
			cinTable[currentHandle].CIN_WIDTH = (int)info.width;
			cinTable[currentHandle].CIN_HEIGHT = (int)info.height;
			cinTable[currentHandle].drawX = (long)info.width;
			cinTable[currentHandle].drawY = (long)info.height;
			cinTable[currentHandle].buf = nullptr;
			cinTable[currentHandle].dirty = qtrue;
			cinTable[currentHandle].startTime = CIN_Now();
			cinTable[currentHandle].lastTime = cinTable[currentHandle].startTime;
			cinTable[currentHandle].status = FMV_PLAY;

			if ( cinTable[currentHandle].alterGameState ) {
				cls.state = CA_CINEMATIC;
			}
			Con_Close();
			if ( !cinTable[currentHandle].silent ) {
				S_RawReset();
				if ( hasDecoupledStems ) {
					cinTable[currentHandle].decoupledAudio = S_CinAudioStart(
						stemMusic.c_str(), stemSfx.c_str(), stemVoice.c_str() );
				}
			}
			if ( hasTimeline && !parsedTimeline.cues.empty() ) {
				cinTable[currentHandle].timeline = new df3::cin::TimelineRunner();
				cinTable[currentHandle].timeline->Load( std::move( parsedTimeline ) );
			}
			if ( cinTable[currentHandle].hSFX && !cinTable[currentHandle].decoupledAudio ) {
				S_StartLocalSound( cinTable[currentHandle].hSFX, CHAN_AUTO );
			}
			Com_DPrintf( "trFMV::play(), playing WebM %s (%ux%u, decoupled=%d)\n",
				name, info.width, info.height, (int)cinTable[currentHandle].decoupledAudio );
			return currentHandle;
		}

		// Not WebM: fall through to legacy RoQ decoder reusing the already-read 16-byte header.
		initRoQ();
		std::memcpy( cin.file, probe, sizeof( probe ) );
	}

	RoQID = (unsigned short)(cin.file[0]) + (unsigned short)(cin.file[1])*256;
	if (RoQID == 0x1084 && RoQ_init())
	{
//		FS_Read (cin.file, cinTable[currentHandle].RoQFrameSize+8, cinTable[currentHandle].iFile);

		cinTable[currentHandle].status = FMV_PLAY;
		Com_DPrintf("trFMV::play(), playing %s\n", arg);

		if (cinTable[currentHandle].alterGameState) {
			cls.state = CA_CINEMATIC;
		}

		Con_Close();

		if ( !cinTable[currentHandle].silent ) {
			S_RawReset();
			if ( hasDecoupledStems ) {
				cinTable[currentHandle].decoupledAudio = S_CinAudioStart(
					stemMusic.c_str(), stemSfx.c_str(), stemVoice.c_str() );
			}
		}
		if ( hasTimeline && !parsedTimeline.cues.empty() ) {
			cinTable[currentHandle].timeline = new df3::cin::TimelineRunner();
			cinTable[currentHandle].timeline->Load( std::move( parsedTimeline ) );
		}

		return currentHandle;
	}
	Com_DPrintf("trFMV::play(), invalid RoQ ID\n");

	RoQShutdown();
	return -1;
}

int CIN_PlayCinematic( const char *arg, int x, int y, int w, int h, int systemBits, const char *psAudioFile /* = NULL */ )
{
	return CIN_PlayCinematicEx( arg, x, y, w, h, systemBits, psAudioFile, nullptr );
}

void CIN_SetExtents (int handle, int x, int y, int w, int h) {
	if (handle < 0 || handle>= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF) return;
	cinTable[handle].xpos = x;
	cinTable[handle].ypos = y;
	cinTable[handle].width = w;
	cinTable[handle].height = h;
	cinTable[handle].dirty = qtrue;
}

void CIN_SetLooping(int handle, qboolean loop) {
	if (handle < 0 || handle>= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF) return;
	cinTable[handle].looping = loop;
}

/*
==================
CIN_ResampleCinematic

Resample cinematic to 256x256 and store in buf2
==================
*/
void CIN_ResampleCinematic(int handle, int *buf2) {
	int ix, iy, *buf3, xm, ym, ll;
	byte	*buf;

	buf = cinTable[handle].buf;

	xm = cinTable[handle].CIN_WIDTH/256;
	ym = cinTable[handle].CIN_HEIGHT/256;
	ll = 8;
	if (cinTable[handle].CIN_WIDTH==512) {
		ll = 9;
	}

	buf3 = (int*)buf;
	if (xm==2 && ym==2) {
		byte *bc2, *bc3;
		int	ic, iiy;

		bc2 = (byte *)buf2;
		bc3 = (byte *)buf3;
		for (iy = 0; iy<256; iy++) {
			iiy = iy<<12;
			for (ix = 0; ix<2048; ix+=8) {
				for(ic = ix;ic<(ix+4);ic++) {
					*bc2=(bc3[iiy+ic]+bc3[iiy+4+ic]+bc3[iiy+2048+ic]+bc3[iiy+2048+4+ic])>>2;
					bc2++;
				}
			}
		}
	} else if (xm==2 && ym==1) {
		byte *bc2, *bc3;
		int	ic, iiy;

		bc2 = (byte *)buf2;
		bc3 = (byte *)buf3;
		for (iy = 0; iy<256; iy++) {
			iiy = iy<<11;
			for (ix = 0; ix<2048; ix+=8) {
				for(ic = ix;ic<(ix+4);ic++) {
					*bc2=(bc3[iiy+ic]+bc3[iiy+4+ic])>>1;
					bc2++;
				}
			}
		}
	} else {
		for (iy = 0; iy<256; iy++) {
			for (ix = 0; ix<256; ix++) {
					buf2[(iy<<8)+ix] = buf3[((iy*ym)<<ll) + (ix*xm)];
			}
		}
	}
}

/*
==================
CIN_DrawCinematic

==================
*/
void CIN_DrawCinematic (int handle) {
	float	x, y, w, h;
	byte	*buf;

	if (handle < 0 || handle>= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF) return;

	if (!cinTable[handle].buf) {
		return;
	}

	x = cinTable[handle].xpos;
	y = cinTable[handle].ypos;
	w = cinTable[handle].width;
	h = cinTable[handle].height;
	buf = cinTable[handle].buf;

	if (cinTable[handle].dirty && (cinTable[handle].CIN_WIDTH != cinTable[handle].drawX || cinTable[handle].CIN_HEIGHT != cinTable[handle].drawY)) {
		int *buf2;

		//buf2 = (int *)Hunk_AllocateTempMemory( 256*256*4 );
		buf2 = (int*)Z_Malloc( 256*256*4, TAG_TEMP_WORKSPACE, qfalse );

		CIN_ResampleCinematic(handle, buf2);

		re.DrawStretchRaw( x, y, w, h, 256, 256, (byte *)buf2, handle, qtrue);
		cinTable[handle].dirty = qfalse;
		Z_Free(buf2); //Hunk_FreeTempMemory(buf2);
		return;
	}

	re.DrawStretchRaw( x, y, w, h, cinTable[handle].drawX, cinTable[handle].drawY, buf, handle, cinTable[handle].dirty);
	cinTable[handle].dirty = qfalse;
}

// external vars so I can check if the game is setup enough that I can play the intro video...
//
extern qboolean	com_fullyInitialized;
extern qboolean s_soundStarted, s_soundMuted;
//
// ... and if the app isn't ready yet (which should only apply for the intro video), then I use these...
//
static char	 sPendingCinematic_Arg	[256]={0};
static char	 sPendingCinematic_s	[256]={0};
static qboolean gbPendingCinematic = qfalse;
//
// This stuff is for EF1-type ingame cinematics...
//
static qboolean qbPlayingInGameCinematic = qfalse;
static qboolean qbInGameCinematicOnStandBy = qfalse;
static char	 sInGameCinematicStandingBy[MAX_QPATH];
static char	 sTextCrawlFixedCinematic[MAX_QPATH];
static qboolean qbTextCrawlFixed = qfalse;
static int	 stopCinematicCallCount = 0;



static qboolean CIN_HardwareReadyToPlayVideos(void)
{
	if (com_fullyInitialized && cls.rendererStarted &&
								cls.soundStarted	&&
								cls.soundRegistered
		)
	{
		return qtrue;
	}

	return qfalse;
}


static void PlayCinematic(const char *arg, const char *s, qboolean qbInGame)
{
	qboolean bFailed = qfalse;

	// CIN-13: while skipping a cutscene, skip any scripted in-game video instead
	// of resetting skippingCinematic and stopping at the video boundary.
	if ( qbInGame && DF3_ShouldSkipQueuedVideo( Cvar_VariableIntegerValue( "skippingCinematic" ) != 0 ) )
	{
		qbInGameCinematicOnStandBy = qfalse;
		sInGameCinematicStandingBy[0] = 0;
		qbTextCrawlFixed = qfalse;
		sTextCrawlFixedCinematic[0] = 0;
		stopCinematicCallCount = 0;
		return;
	}

	if ( !qbInGame )
	{
		Cvar_Set( "timescale", "1" );
		Cvar_Set( "skippingCinematic", "0" );
	}

	if(qbInGameCinematicOnStandBy == qfalse)
	{
		qbTextCrawlFixed = qfalse;
	}
	else
	{
		qbInGameCinematicOnStandBy = qfalse;
	}

	int bits = qbInGame?0:CIN_system;

	Com_DPrintf("CL_PlayCinematic_f\n");

	char sTemp[1024];
	CIN_ResolveVideoPath( arg, sTemp, sizeof( sTemp ) );
	arg = &sTemp[0];

	extern qboolean S_FileExists( const char *psFilename );
	if (S_FileExists( arg ))
	{
		SCR_StopCinematic();
		// command-line hack to avoid problems when playing intro video before app is fully setup...
		//
		if (!CIN_HardwareReadyToPlayVideos())
		{
			Q_strncpyz(sPendingCinematic_Arg,arg, 256);
			Q_strncpyz(sPendingCinematic_s , (s&&s[0])?s:"", 256);
			gbPendingCinematic = qtrue;
			return;
		}

		qbPlayingInGameCinematic = qbInGame;

		// THE NAME WITHOUT ITS EXTENSION, because four decisions below hang on
		// WHICH film this is and none of them cares what it is stored in.
		char	sBaseName[ MAX_QPATH ];
		COM_StripExtension( arg, sBaseName, sizeof( sBaseName ) );

		const df3MovieDesc_t *movie = DF3_FindMovieDesc( DF3_GameDesc(), sBaseName );

		if ( ( s && s[0] == '1' ) || ( movie && movie->hold ) ) {
			bits |= CIN_hold;
		}
		if ( movie && movie->holdFirst ) {
			bits |= CIN_holdFirst;
		}
		if (s && s[0] == '2') {
			bits |= CIN_loop;
		}

		S_StopAllSounds ();


		////////////////////////////////////////////////////////////////////
		//
		// work out associated audio-overlay and RmlUi crawl parameters from
		// game.dfscript (ARC-89 / FMT-14 / UI-84).
		//
		extern cvar_t *s_language;
		qboolean	bIsForeign	= (qboolean)(s_language && Q_stricmp(s_language->string,"english") && Q_stricmp(s_language->string,""));
		const char *psAudioFile	= nullptr;
		qboolean	bHasCrawl	= qfalse;
		if ( movie )
		{
			if ( movie->audio[0] )
			{
				psAudioFile = movie->audio;
			}
			if ( movie->crawlIntro[0] || movie->crawlLogo[0] || movie->crawlTitle[0] || movie->crawlText[0] )
			{
				bHasCrawl = qtrue;
			}
			if ( bIsForeign && movie->foreignAudio[0] )
			{
				psAudioFile = movie->foreignAudio;
				if ( movie->foreignSilent )
				{
					bits |= CIN_silent;
				}
			}
		}
		//
		////////////////////////////////////////////////////////////////////

		CL_handle = CIN_PlayCinematicEx( arg, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, bits, psAudioFile, movie );
		if (CL_handle >= 0)
		{
			do
			{
				SCR_RunCinematic();
			}
			while (CL_handle >= 0 && cinTable[CL_handle].buf == nullptr && cinTable[CL_handle].status == FMV_PLAY);		// wait for first frame (load codebook and sound)

			if (qbInGame)
			{
				Cvar_SetValue( "cl_paused", 1);	// remove-menu call will have unpaused us, so we sometimes need to re-pause
			}
			else
			{
				// LOAD-08: warm the next level's core files while a transition cinematic plays.
				const std::string nextMap = df3::ParseNextMapCommand( Cvar_VariableString( "nextmap" ) );
				if ( !nextMap.empty() )
				{
					FS_PreloadMap( nextMap.c_str() );
				}
			}

			CL_iPlaybackStartTime = cls.realtime;	// special use to avoid accidentally skipping ingame videos via fast-firing

			if ( bHasCrawl && movie )
			{
				CL_RmlCrawlStart( movie->crawlIntro, movie->crawlLogo, movie->crawlTitle, movie->crawlText );
			}
		}
		else
		{
			// failed to open video...
			//
			bFailed = qtrue;
		}
	}
	else
	{
		// failed to open video...
		//
		bFailed = qtrue;
	}

	if (bFailed)
	{
		Com_Printf(S_COLOR_RED "PlayCinematic(): Failed to open \"%s\"\n",arg);
		//S_RestartMusic();	//restart the level music
		SCR_StopCinematic();	// I know this seems pointless, but it clears a bunch of vars as well
	}
	else
	{
		// this doesn't work for now...
		//
//		if (cls.state == CA_ACTIVE){
//			re.InitDissolve(qfalse);	// so we get a dissolve between previous screen image and cinematic
//		}
	}
}


qboolean CL_CheckPendingCinematic(void)
{
	if ( gbPendingCinematic && CIN_HardwareReadyToPlayVideos() )
	{
		gbPendingCinematic = qfalse;	// BEFORE next line, or we get recursion
		PlayCinematic(sPendingCinematic_Arg,sPendingCinematic_s[0]?sPendingCinematic_s:nullptr,qfalse);
		return qtrue;
	}
	return qfalse;
}

/*
==================
CL_CompleteCinematic
==================
*/
void CL_CompleteCinematic( char *args, int argNum ) {
	if ( argNum == 2 )
		Field_CompleteFilename( "video", "roq", qtrue, qfalse );
}

void CL_PlayCinematic_f(void)
{
	const char	*arg, *s;

	arg = Cmd_Argv( 1 );
	s = Cmd_Argv(2);
	PlayCinematic(arg,s,qfalse);
}

void CL_PlayInGameCinematic_f(void)
{
	const char *arg = Cmd_Argv( 1 );
	if (cls.state == CA_ACTIVE)
	{
		PlayCinematic(arg,nullptr,qtrue);
	}
	else if( !qbInGameCinematicOnStandBy )
	{
		Q_strncpyz(sInGameCinematicStandingBy, arg, MAX_QPATH);
		qbInGameCinematicOnStandBy = qtrue;
	}
	else
	{
		// hack in order to fix text crawl --eez
		Q_strncpyz(sTextCrawlFixedCinematic, arg, MAX_QPATH);
		qbTextCrawlFixed = qtrue;
	}
}


// Externally-called only, and only if cls.state == CA_CINEMATIC (or CL_IsRunningInGameCinematic() == true now)
//
void SCR_DrawCinematic (void)
{
	if (CL_InGameCinematicOnStandBy())
	{
		PlayCinematic(sInGameCinematicStandingBy,nullptr,qtrue);
	}
	else if( qbTextCrawlFixed && stopCinematicCallCount > 1)
	{
		PlayCinematic(sTextCrawlFixedCinematic, nullptr, qtrue);
	}

	if (CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES) {
		CIN_DrawCinematic(CL_handle);
	}

	// HOW FAR THROUGH THE HOLD, over the film.
	{
		const float hold = CL_CinematicHoldFraction();

		if ( hold > 0.0f ) {
			const float	barW = SCREEN_WIDTH * 0.18f;
			const float	barH = 6.0f;
			const float	barX = ( SCREEN_WIDTH - barW ) * 0.5f;
			const float	barY = SCREEN_HEIGHT - ( barH * 4.0f );
			const vec4_t back  = { 0.0f, 0.0f, 0.0f, 0.55f };
			const vec4_t front = { 1.0f, 1.0f, 1.0f, 0.85f };

			SCR_FillRect( barX - 1.0f, barY - 1.0f, barW + 2.0f, barH + 2.0f, back );
			SCR_FillRect( barX, barY, barW * ( hold > 1.0f ? 1.0f : hold ), barH, front );
		}
	}
}

// Which key is being held to end the film, and since when.
//
// One key at a time: the second one pressed replaces the first, which is what
// somebody rolling their hand across the keyboard means, and it is also the
// only reading that does not need a table. Real time rather than level time -
// there is no level.
static int		cinHoldKey  = -1;
static int64_t	cinHoldSince = 0;

void CL_CinematicHoldBegan( int key )
{
	cinHoldKey = key;
	cinHoldSince = cls.realtime;
}

void CL_CinematicHoldEnded( int key )
{
	if ( key == cinHoldKey )
	{
		cinHoldKey = -1;
		cinHoldSince = 0;
	}
}

void CL_CinematicHoldForget( void )
{
	cinHoldKey = -1;
	cinHoldSince = 0;
}

// How far through the hold the player is, 0 to 1, for whoever draws it.
// Zero when nothing is held, which is also what an indicator wants.
float CL_CinematicHoldFraction( void )
{
	int need;

	if ( cinHoldKey < 0 )
	{
		return 0.0f;
	}
	need = cl_cinematicSkipHold->integer;
	if ( need <= 0 )
	{
		return 1.0f;
	}
	return (float)( cls.realtime - cinHoldSince ) / (float)( static_cast<int64_t>( need ) * DF3_USEC_PER_MSEC );
}

void SCR_RunCinematic (void)
{
	CL_CheckPendingCinematic();

	// Held long enough? Then the film ends. Counted here rather than in the key
	// handler because a key going down is one event and a key being held is a
	// duration, and only something that runs every frame can measure one.
	if ( cinHoldKey >= 0 && CL_CinematicHoldFraction() >= 1.0f )
	{
		Com_Printf( "cinematic skip: a key was held for %i ms\n",
			DF3_UsToMs( cls.realtime - cinHoldSince ) );
		CL_CinematicHoldForget();
		SCR_StopCinematic( qtrue );
		return;
	}

	if (CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES) {
		e_status Status = CIN_RunCinematic(CL_handle);

		if (CL_IsRunningInGameCinematic() && Status == FMV_IDLE && !cinTable[CL_handle].holdAtEnd && !cinTable[CL_handle].holdAtStart)
		{
			SCR_StopCinematic();	// change ROQ from FMV_IDLE to FMV_EOF, and clear some other vars
		}
	}
}

void SCR_StopCinematic( qboolean bAllowRefusal /* = qfalse */ )
{
	const qboolean wasInGame = CL_IsRunningInGameCinematic();

	if ( bAllowRefusal )
	{
		// Only apply the short playback refusal when hold-to-skip is disabled (0 ms);
		// holding for cl_cinematicSkipHold already prevents accidental taps.
		if ( cl_cinematicSkipHold && cl_cinematicSkipHold->integer <= 0
			&& ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES )
			&& cls.realtime < CL_iPlaybackStartTime + 1200LL * DF3_USEC_PER_MSEC )
		{
			return;
		}
	}

	if ( wasInGame )
	{
		Com_DPrintf("In-game Cinematic Stopped\n");
	}

	// CIN-13: player-initiated skip (bAllowRefusal) ends the entire video chain
	// (including standby/text-crawl follow-ups) and latches skippingCinematic=1 so
	// an immediately-following scripted camera cutscene is skipped too.
	if ( bAllowRefusal )
	{
		CL_RmlCrawlStop();
		if ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES )
		{
			CIN_StopCinematic( CL_handle );
			S_StopAllSounds();
			CL_handle = -1;
			if ( wasInGame )
			{
				re.InitDissolve( qfalse );
			}
		}
		if ( cls.state == CA_CINEMATIC )
		{
			Com_DPrintf("Cinematic Stopped\n");
			cls.state = CA_DISCONNECTED;
		}
		qbTextCrawlFixed = qfalse;
		sTextCrawlFixedCinematic[0] = 0;
		stopCinematicCallCount = 0;
		qbPlayingInGameCinematic = qfalse;
		qbInGameCinematicOnStandBy = qfalse;
		sInGameCinematicStandingBy[0] = 0;
		Cvar_SetValue( "cl_paused", 0 );
		if ( wasInGame )
		{
			Cvar_Set( "skippingCinematic", "1" );
			Cvar_Set( "timescale", "100" );
		}
		if ( cls.state != CA_DISCONNECTED )
		{
			S_RestartMusic();
		}
		return;
	}

	CL_RmlCrawlStop();

	if (CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES &&
		stopCinematicCallCount != 1) {			// hello no, don't want this plz
		CIN_StopCinematic(CL_handle);
		S_StopAllSounds ();
		CL_handle = -1;
		if (wasInGame){
			re.InitDissolve(qfalse);	// dissolve from cinematic to underlying ingame
		}
	}

	if (cls.state == CA_CINEMATIC)
	{
		Com_DPrintf("Cinematic Stopped\n");
		cls.state =  CA_DISCONNECTED;
	}

	if(sInGameCinematicStandingBy[0] &&
		qbTextCrawlFixed)
	{
		// Hacky fix to help deal with broken text crawl..
		// If we are skipping past the one on standby, DO NOT SKIP THE OTHER ONES!
		stopCinematicCallCount++;
	}
	else if(stopCinematicCallCount == 1)
	{
		stopCinematicCallCount++;
	}
	else
	{
		// Skipping the last one in the list, go ahead and kill it.
		qbTextCrawlFixed = qfalse;
		sTextCrawlFixedCinematic[0] = 0;
		stopCinematicCallCount = 0;
	}

	if(stopCinematicCallCount != 2)
	{
		qbPlayingInGameCinematic = qfalse;
		qbInGameCinematicOnStandBy = qfalse;
		sInGameCinematicStandingBy[0]=0;
		Cvar_SetValue( "cl_paused", 0 );
	}
	if (cls.state != CA_DISCONNECTED)	// cut down on needless calls to music code
	{
		S_RestartMusic();	//restart the level music
	}
}


void CIN_UploadCinematic(int handle) {
	if (handle >= 0 && handle < MAX_VIDEO_HANDLES) {
		if (!cinTable[handle].buf) {
			return;
		}
		if (cinTable[handle].playonwalls <= 0 && cinTable[handle].dirty) {
			if (cinTable[handle].playonwalls == 0) {
				cinTable[handle].playonwalls = -1;
			} else {
				if (cinTable[handle].playonwalls == -1) {
					cinTable[handle].playonwalls = -2;
				} else {
					cinTable[handle].dirty = qfalse;
				}
			}
		}

		// Resample the video if needed
		if (cinTable[handle].dirty && (cinTable[handle].CIN_WIDTH != cinTable[handle].drawX || cinTable[handle].CIN_HEIGHT != cinTable[handle].drawY))  {
			int *buf2;

			buf2 = (int *)Z_Malloc(256*256*4, TAG_TEMP_WORKSPACE, qfalse);

			CIN_ResampleCinematic(handle, buf2);

			re.UploadCinematic( 256, 256, (byte *)buf2, handle, qtrue);
			cinTable[handle].dirty = qfalse;
			Z_Free(buf2);
		} else {
			// Upload video at normal resolution
			re.UploadCinematic( cinTable[handle].drawX, cinTable[handle].drawY,
					cinTable[handle].buf, handle, cinTable[handle].dirty);
			cinTable[handle].dirty = qfalse;
		}

		if (cl_inGameVideo->integer == 0 && cinTable[handle].playonwalls == 1) {
			cinTable[handle].playonwalls--;
		}
		else if (cl_inGameVideo->integer != 0 && cinTable[handle].playonwalls != 1) {
			cinTable[handle].playonwalls = 1;
		}
	}
}


qboolean CL_IsRunningInGameCinematic(void)
{
	return qbPlayingInGameCinematic;
}

qboolean CL_InGameCinematicOnStandBy(void)
{
	return qbInGameCinematicOnStandBy;
}


