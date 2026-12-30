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

#ifndef __TR_TYPES_H
#define __TR_TYPES_H

#define	MAX_DLIGHTS		256			// PBR-59: dynamic lights in SSBO + 8-word (256-bit) cluster bitmask
#define	REFENTITYNUM_BITS	11		// can't be increased without changing drawsurf bit packing
#define	REFENTITYNUM_MASK	((1<<REFENTITYNUM_BITS) - 1)
// the last N-bit number (2^REFENTITYNUM_BITS - 1) is reserved for the special world refentity,
//  and this is reflected by the value of MAX_REFENTITIES (which therefore is not a power-of-2)
#define	MAX_REFENTITIES		((1<<REFENTITYNUM_BITS) - 1)
#define	REFENTITYNUM_WORLD	((1<<REFENTITYNUM_BITS) - 1)

// renderfx flags
#define	RF_MORELIGHT		0x00001	// allways have some light (viewmodel, some items)
#define	RF_THIRD_PERSON		0x00002	// don't draw through eyes, only mirrors (player bodies, chat sprites)
#define	RF_FIRST_PERSON		0x00004	// only draw through eyes (view weapon, damage blood blob)
#define	RF_DEPTHHACK		0x00008	// for view weapon Z crunching
#define RF_NODEPTH			0x00010	// No depth at all (seeing through walls)

#define RF_VOLUMETRIC		0x00020	// fake volumetric shading

#define	RF_NOSHADOW			0x00040	// don't add stencil shadows

#define RF_LIGHTING_ORIGIN	0x00080	// use refEntity->lightingOrigin instead of refEntity->origin
									// for lighting.  This allows entities to sink into the floor
									// with their origin going solid, and allows all parts of a
									// player to get the same lighting
#define	RF_SHADOW_PLANE		0x00100	// use refEntity->shadowPlane
#define	RF_WRAP_FRAMES		0x00200	// mod the model frames by the maxframes to allow continuous
										// animation without needing to know the frame count
#define	RF_CAP_FRAMES		0x00400	// cap the model frames by the maxframes for one shot anims

#define RF_ALPHA_FADE		0x00800	// hacks blend mode and uses whatever the set alpha is.
#define RF_PULSATE			0x01000	// for things like a dropped saber, where we want to add an extra visual clue
#define RF_RGB_TINT			0x02000	// overrides ent RGB color to the specified color

#define RF_FORKED			0x04000	// override lightning to have forks
#define RF_TAPERED			0x08000	// lightning tapers
#define RF_GROW				0x10000	// lightning grows from start to end during its life

#define RF_SETANIMINDEX		0x20000	//use backEnd.currentEntity->e.skinNum for R_BindAnimatedImage

#define RF_DISINTEGRATE1	0x40000	// does a procedural hole-ripping thing.
#define RF_DISINTEGRATE2	0x80000	// does a procedural hole-ripping thing with scaling at the ripping point

#define RF_G2MINLOD		   0x100000	// force Lowest lod on g2

#define RF_SHADOW_ONLY	   0x200000 //add surfs for shadowing but don't draw them normally -rww

#define	RF_DISTORTION	   0x400000	//area distortion effect -rww

#define RF_FORCE_ENT_ALPHA	0x800000 // override shader alpha settings
#define RF_FORCE_SIGHT	   0x1000000 // MIG-07: write Force Sight stencil ID (1..4) in main pass
#define RF_HOLOGRAM		   0x2000000 // CIN-15: 3D hologram projection (scanlines + Fresnel rim + flicker)
#define RF_SPACE_LIGHT	   0x4000000 // CIN-03: 3-point orbital starlight fallback when lightgrid is dark

// ENG-34: Dynamic single-pass PBR material overlay modes (mirror tr_material_overlay.h).
#define DF3_OVERLAY_NONE       0
#define DF3_OVERLAY_SHOCK      1
#define DF3_OVERLAY_PROTECT    2
#define DF3_OVERLAY_ABSORB     3
#define DF3_OVERLAY_RAGE_DRAIN 4
#define DF3_OVERLAY_SCORCH     5
#define DF3_OVERLAY_TECH       6
#define DF3_OVERLAY_SHIELD_HIT 7
#define DF3_OVERLAY_CLOAK      8
#define DF3_OVERLAY_HOLO_GRID  9

// ENG-34: Procedural Light Cookie / Gobo projection request.
typedef struct refCookieLight_s {
	vec3_t		origin;
	vec3_t		color;
	float		radius;
	vec3_t		dir;			// projection forward axis
	int			cookieType;		// 0=none, 1=grate, 2=blinds, 3=fan, 4=caustics, 5=imperial, 6=spot
	float		scale;			// spatial pattern scale (<=0 -> 3.0)
	float		coneDeg;		// full cone angle in degrees (<=0 -> omni)
	float		softness;		// cone softness [0.02..0.95]
	float		speed;			// animation speed (rad/s)
	float		phase;			// initial phase offset
	float		contrast;		// modulation contrast [0..1]
	float		volumetric;		// P4-3: local volumetric light shaft intensity (<0 auto, 0 off, >0 scale)
} refCookieLight_t;

// ENG-54 / ENG-02: Skinned impact scorch mark request for direct-pose DFO entities.
typedef struct {
	int			entityKey;		// matches refEntity_t::dfoEntityKey (> 0)
	qhandle_t	hModel;			// DFO model handle
	vec3_t		entOrigin;		// entity world origin
	vec3_t		entAxis[3];		// entity world 3x3 axis (may include scale)
	vec3_t		hitLocation;	// world impact point
	vec3_t		rayDirection;	// incoming unit ray direction (world space)
	float		sizeU;			// mark extent along uaxis (units)
	float		sizeV;			// mark extent across vaxis (units)
	float		depth;			// projection slab thickness (units)
	float		theta;			// roll around rayDirection (radians)
	qhandle_t	shader;			// burn or additive ember shader handle
	int			lifeTimeMs;		// <= 0 persistent until FIFO eviction
	int			fadeOutMs;		// fade-out duration ending at expiry
	float		tint[4];		// RGBA tint [0..1]
	qboolean	fadeRGB;		// qtrue = quadratic RGB cooling (additive glow)
	const float	*skinMatrices;	// optional live pose (numBones * 12 floats)
	int			numBones;
} refDfoScorch_t;

// refdef flags
#define RDF_NOWORLDMODEL	1		// used for player configuration screen
#define RDF_HYPERSPACE		4		// teleportation effect

#define RDF_SKYBOXPORTAL	8
#define RDF_DRAWSKYBOX		16		// the above marks a scene as being a 'portal sky'.  this flag says to draw it or not

#define RDF_doLAGoggles		32		// Light Amp goggles
#define RDF_doFullbright	64		// Light Amp goggles
#define RDF_ForceSightOn	128		// using force sight
#define RDF_CAMERA_CUT		256		// hard editorial cut: reset auto-exposure / temporal history (CAM-01)


extern int	skyboxportal;
extern int	drawskyboxportal;

typedef byte color4ub_t[4];

typedef struct {
	vec3_t		xyz;
	float		st[2];
	byte		modulate[4];
} polyVert_t;

typedef struct poly_s {
	qhandle_t			hShader;
	int					numVerts;
	polyVert_t			*verts;
} poly_t;

// MIG-02: Renderer-side projected world decal request (replaces cg_marks.cpp CPU polys).
typedef struct refDecal_s {
	qhandle_t			hShader;
	vec3_t				origin;
	vec3_t				dir;			// plane normal
	float				orientation;	// degrees around dir
	float				radius;
	float				rgba[4];		// 0..1 base color & alpha
	qboolean			alphaFade;		// qtrue: fade alpha; qfalse: fade RGB
	int					spawnTimeMs;	// creation time in refdef ms
	int					durationMs;		// total lifetime in ms (0 -> 10000)
	int					fadeMs;			// fade tail in ms (0 -> 1000)
	int					ageOffsetMs;	// >0 starts partially aged (e.g. saber glow: 8500)
	qboolean			useSegment;		// elongated quad along origin -> endPoint
	vec3_t				endPoint;
	float				uvScale[2];		// custom UV scale when useSegment == qtrue
} refDecal_t;

typedef enum
{
	RT_MODEL,
	RT_POLY,
	RT_SPRITE,
	RT_ORIENTED_QUAD,
	RT_LINE,
	RT_ELECTRICITY,
	RT_CYLINDER,
	RT_LATHE,
	RT_BEAM,
	RT_THRUSTER,			// ENG-58: procedural 3D ion thruster plume + Mach shock diamonds + dlight
	RT_LIGHT_CONE,			// ENG-59: procedural 3D volumetric lamp/projector light cone
	RT_PORTALSURFACE,		// doesn't draw anything, just info for portals
	RT_CLOUDS,

	RT_MAX_REF_ENTITY_TYPE
} refEntityType_t;

typedef struct {
	refEntityType_t	reType;
	int			renderfx;

	qhandle_t	hModel;				// opaque type outside refresh

	// most recent data
	vec3_t		lightingOrigin;		// so multi-part models can be lit identically (RF_LIGHTING_ORIGIN)
	float		shadowPlane;		// projection shadows go here, stencils go slightly lower

	vec3_t		axis[3];			// rotation vectors
	qboolean	nonNormalizedAxes;	// axis are not normalized, i.e. they have scale
	float		origin[3];			// also used as MODEL_BEAM's "from"
	int			frame;				// also used as MODEL_BEAM's diameter

	// previous data for frame interpolation
	float		oldorigin[3];		// also used as MODEL_BEAM's "to"
	int			oldframe;
	float		backlerp;			// 0.0 = current, 1.0 = old

	// texturing
	int			skinNum;			// inline skin index

	qhandle_t	customSkin;			// NULL for default skin
	qhandle_t	customShader;		// use one image for the entire thing

	// misc
	byte		shaderRGBA[4];		// colors used by colorSrc=vertex shaders
	byte		forceSightColor;	// MIG-07: stencil ID 1..4 when RF_FORCE_SIGHT is set
	byte		overlayMode;		// ENG-34: DF3_OVERLAY_* single-pass PBR overlay mode (0 = off)
	byte		overlayIntensity;	// ENG-34: 0..255 overlay strength
	byte		overlayRGBA[4];		// ENG-34: optional custom sRGB tint (0,0,0 -> mode default)
	float		overlayHitDir[3];	// CIN-03: model-local impact unit vector for DF3_OVERLAY_SHIELD_HIT
	float		overlayHitSpread;	// CIN-03: angular splash radius [0.2..1.0] for shield ripple
	float		shaderTexCoord[2];	// texture coordinates used by tcMod=vertex modifiers
	float		shaderTime;			// subtracted from refdef time to control effect start times

	// extra sprite information
	float		radius;

	// This doesn't have to be unioned, but it does make for more meaningful variable names :)
	union
	{
		float		rotation;
		float		endTime;
		float		coneLength;
	};

	vec3_t		angles;				// rotation angles
	vec3_t		modelScale;			// axis scale for models

	// Direct per-frame evaluated DFO pose (REF-04: unified native DFO path).
	const float	*dfoSkinMatrices;	// numDfoBones * 12 floats (row-major 3x4)
	int			numDfoBones;
	const float	*dfoMorphWeights;	// numDfoMorphs floats
	int			numDfoMorphs;
	uint64_t	dfoHiddenSurfaceMask;	// bit m hides geoset meshSlot m (EF2 MDL_SURFACE_NODRAW)
	int			dfoEntityKey;		// ENG-02: persistent entity key (> 0) for skinned DFO scorches

} refEntity_t;


#define	MAX_RENDER_STRINGS			8
#define	MAX_RENDER_STRING_LENGTH	32

typedef struct {
	int			x, y, width, height;
	float		fov_x, fov_y;
	vec3_t		vieworg;
	vec3_t		viewaxis[3];		// transformation matrix
	int			viewContents;		// world contents at vieworg

	// time in milliseconds for shader effects and other time dependent rendering issues
	int			time;

	int			rdflags;			// RDF_NOWORLDMODEL, etc

	// 1 bits will prevent the associated area from rendering at all
	byte		areamask[MAX_MAP_AREA_BYTES];

	// Per-frame virtual camera optical DoF lens parameters (CAM-04 / FX-03).
	// Zero-initialized by default so normal gameplay is always deep focus (sharp).
	qboolean	dofEnable;
	float		dofFocusDist;
	float		dofFocusRange;
	float		dofAperture;
	float		dofMaxBlur;

	// Per-frame volumetric height fog from cgame (REF-04: avoids clobbering user cvars).
	qboolean	heightFogEnable;
	float		heightFogColor[3];
	float		heightFogDensity;
	float		heightFogFalloff;
	float		heightFogPlaneZ;
	float		heightFogStartDist;
	float		heightFogMaxOpacity;

	// Per-frame EF2 world farplane fog override from cgame (ARCH-03).
	qboolean	farplaneFogOverride;
	float		farplaneFogDist;
	float		farplaneFogColor[3];

	// Per-frame right-visor impact chromatic aberration pulse (0..0.5, REF-04).
	float		visorHitChromatic;

	// Per-frame dynamic deck alert lighting state (RND-01: 0=normal, 1=caution, 2=red, 3=blackout).
	int			deckAlertMode;
	float		deckAlertIntensity;

	// Per-frame 3D tactical scanner wave (RND-01).
	qboolean	tacticalScanEnable;
	vec3_t		tacticalScanOrigin;
	float		tacticalScanRadius;
	float		tacticalScanIntensity;
	float		tacticalScanColor[3];

	// Per-frame 3-point space lighting rig for space cinematics & skyportals (CIN-03).
	qboolean	spaceLightEnable;
	vec3_t		spaceKeyDir;
	vec3_t		spaceKeyColor;
	vec3_t		spaceFillColor;
	vec3_t		spaceRimColor;

	// Per-frame procedural starfield, orbital planet, warp streaks, air particles & LUT (ENV-01).
	qboolean	skyOrbitalOverride;
	char		skyOrbitalPreset[32];
	float		skyWarpSpeed;
	vec3_t		skyWarpDir;
	char		airParticlesPreset[32];
	float		airParticlesDensity;
	char		lutName[32];
	float		lutIntensity;

	// text messages for deform text shaders
//	char		text[MAX_RENDER_STRINGS][MAX_RENDER_STRING_LENGTH];
} refdef_t;

// FX-17 / VOL-12 / RND-01: 80-byte GPU-instanced FX billboard/ribbon/beam record.
// Layout matches GpuFxInstance in tr_fx_batch.h and fx_particle.vert (std430).
enum {
	RFX_MODE_BILLBOARD       = 0,
	RFX_MODE_ORIENTED_QUAD   = 1,
	RFX_MODE_RIBBON_LINE     = 2,
	RFX_MODE_VELOCITY_STREAK = 3,
	RFX_MODE_ENERGY_BEAM     = 4
};

enum {
	RFX_FLAG_DEPTH_HACK       = 1,
	RFX_FLAG_PORTAL           = 2,
	RFX_FLAG_BLEND_ALPHA      = ( 1 << 2 ),
	RFX_FLAG_BLEND_ADDITIVE   = ( 2 << 2 ),
	RFX_FLAG_BLEND_PREMUL     = ( 3 << 2 )
};

typedef struct refFxInstance_s {
	float		posRadius[4];
	float		axisOrEnd[4];
	float		color[4];
	float		fxParams[4];
	float		fireParams[4];
} refFxInstance_t;


// One vertex of a two-dimensional mesh, in the layout an interface library hands
// them over in: a position, a texture coordinate and a colour, per vertex.
//
// The renderer's own 2D path draws quads with one colour apiece, which is
// enough for a picture and not enough for a document - a gradient, a rounded
// corner and antialiased text all put a different colour on each corner.
typedef struct {
	float		x, y;
	float		s, t;
	byte		colour[4];
} r2dVertex_t;

// One glyph of a laid-out string: where it goes and where it comes from.
typedef struct {
	float		x0, y0, x1, y1;
	float		s0, t0, s1, t1;
} fontGlyphQuad_t;

// What a font is, as a caller laying text out needs to know it. Ascender and
// descender are from the baseline, both positive, and lineHeight is what to add
// to move down one line - which is not their sum, because a font has leading.
typedef struct {
	float		ascender;
	float		descender;
	float		lineHeight;
	float		pointSize;
} fontMetrics_t;

typedef enum {
	STEREO_CENTER,
	STEREO_LEFT,
	STEREO_RIGHT
} stereoFrame_t;


/*
** glconfig_t
**
** Contains variables specific to the OpenGL configuration
** being run right now.  These are constant once the OpenGL
** subsystem is initialized.
*/
typedef enum {
	TC_NONE,
	TC_S3TC,
	TC_S3TC_DXT
} textureCompression_t;

typedef struct glconfig_s {
	const char				*renderer_string;
	const char				*vendor_string;
	const char				*version_string;
	const char				*extensions_string;
	int						maxTextureSize;			// queried from GL
	int						maxActiveTextures;		// multitexture ability
	float					maxTextureFilterAnisotropy;

	int						colorBits, depthBits, stencilBits;

	textureCompression_t	textureCompression;
	qboolean				textureEnvAddAvailable;
	qboolean				textureFilterAnisotropicAvailable;
	qboolean				clampToEdgeAvailable;

	int						vidWidth, vidHeight;

	// The 2D space the head-up display works in: 480 units tall, like the
	// virtual screen has always been, and as many units wide as the window's
	// aspect calls for. 640 on a 4:3 display, 853 on 16:9, 1138 on 21:9.
	float					virtualWidth;

	int						displayFrequency;

	qboolean				doStencilShadowsInOneDrawcall;

	// synonymous with "does rendering consume the entire screen?", therefore
	// a Voodoo or Voodoo2 will have this set to TRUE, as will a Win32 ICD that
	// used CDS.
	qboolean				isFullscreen;
	qboolean				stereoEnabled;
} glconfig_t;

// ENG-22: Renderer telemetry snapshot exported for dev_dump_frame.
typedef struct df3FrameTelemetry_s {
	float		exposure;
	qboolean	exposureKnown;
	int			drawShaders;
	int			drawSurfaces;
	int			drawVertices;
	int			drawTriangles;
	uint64_t	vramUsageBytes;
	uint64_t	vramBudgetBytes;
	int			debugViewMode;
	char		debugViewName[32];
	uint32_t	frameCount;
	qboolean	iblActive;
} df3FrameTelemetry_t;

#endif	// __TR_TYPES_H
