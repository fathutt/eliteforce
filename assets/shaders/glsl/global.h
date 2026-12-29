#ifndef SHADER_SHARED_H
#define SHADER_SHARED_H

#ifndef GLOBAL_SHADER_C
	#define GLSL
    #define USE_VK_PBR
#endif

#ifdef GLSL
    #define VK_DLIGHT_GPU

    #define M_PI 3.1415926535897932384626433832795

    // USE_LIGHT_DYNAMIC IS THE FOURTH, AND IT CARRIES NO STATIC LIGHT AT ALL.
    //
    // The other three say where a surface's own lighting comes from - a
    // lightmap, a light vector, the vertex colour. This one says there is none
    // and the surface still takes DYNAMIC lights, which is a combination the
    // renderer had no way to express and needed the day the lights moved into
    // the material's own shader.
    //
    // Before that move a light was an extra additive pass over any surface with
    // a lighting stage, whatever its rgbGen was; after it, a surface reaches the
    // summed-lights code only if it compiled a per-pixel lighting variant, and a
    // "rgbGen const" wall compiled none. So a lamp lit it before and did not
    // after - see PBR-24.
    #if defined(USE_LIGHTMAP) || defined(USE_LIGHT_VECTOR) || defined(USE_LIGHT_VERTEX) \
	    || defined(USE_LIGHT_DYNAMIC)
	    #define USE_LIGHT
    #endif

    #if defined(USE_LIGHT)
	    #define PER_PIXEL_LIGHTING 
    #endif
#endif

#if defined(USE_VBO_SKINNED) || defined(USE_VBO_STATIC)
	#define USE_VBO_MODEL
#endif

// descriptor idx
#define VK_DESC_UNIFORM					0
#define VK_DESC_TEXTURE0				1
#define VK_DESC_TEXTURE1				2
#define VK_DESC_TEXTURE2				3
#define VK_DESC_FOG_COLLAPSE			4
#ifdef USE_VK_PBR
// One set for all of the physically-based textures, with a binding each,
// instead of one set apiece.
//
// A descriptor SET is the scarce thing in Vulkan: the guaranteed minimum is
// four and eight is what Intel integrated parts, MoltenVK and most mobile
// report. Five sets holding one image each pushed the count to ten, so the
// whole PBR path switched itself off on all of them - and on the software
// rasteriser the bench runs, which is why nothing in this branch had ever been
// looked at by the validation layer.
//
// Bindings are not scarce in the same way, so the same five images at
// VK_DESC_PBR cost one set and the count comes down to six.
#define VK_DESC_PBR						5
#define VK_DESC_PBR_BRDFLUT_BINDING		0
#define VK_DESC_PBR_NORMAL_BINDING		1
#define VK_DESC_PBR_PHYSICAL_BINDING	2
#define VK_DESC_PBR_CUBEMAP_BINDING		3
#define VK_DESC_PBR_DELUXE_BINDING		4
#define VK_DESC_PBR_IRRADIANCE_BINDING	5
#define VK_DESC_PBR_BINDING_COUNT		6
#define VK_DESC_COUNT					6
#else
#define VK_DESC_COUNT					5
#endif

// The shadow atlas grid. Six faces of a cube, unwrapped three across and two
// down. Shared with the C++ side, which is the point of this header: the
// fragment shader turns a direction into a tile index and the renderer turns a
// tile index into a viewport, and if those two disagreed by one the shadow would
// be a picture of the wrong face.
#define SHADOW_TILE_COLS				3
#define SHADOW_TILE_ROWS				2
#define SHADOW_FACE_COUNT				6

// How many lights the atlas can hold at once, which is a CEILING and not a
// count: r_shadowMapLights says how many are actually made, and one light is
// still the ordinary case.
//
// The grid grows downwards - light s owns rows s*2 and s*2+1 - so the atlas is
// three tiles across and twice this many down, and the memory goes with it: at
// a tile of 1024 and a 32-bit depth format one light is 24 MB and four are 96.
// That is why four is the ceiling and two the default. MAX_DLIGHTS is 32 and
// always will be more than this; the lights that get no slot light without a
// shadow, which is what they did before any of this existed.
#define MAX_SHADOW_LIGHTS				4

// THE CLUSTER GRID, shared with the C++ side because both ends index it and a
// disagreement of one would light the wrong part of the room.
//
// Sixteen by nine is the shape of the frame. Sixteen slices in depth is the
// number the UNIFORM BLOCK chose, not the picture: the mask lives in the light
// block that is already bound rather than in a storage buffer with a descriptor
// of its own - see tr_cluster.h for the whole of that argument - and a uniform
// block has a hard ceiling. maxUniformBufferRange is guaranteed to be no more
// than 16384 bytes, and vkUniformLight_t was already 3456 of them, so the grid
// gets 12928 and not a byte more. Twenty-four slices is 3456 clusters, 13824
// bytes packed, and does not fit; sixteen is 2304 clusters, 9216 bytes, and
// leaves the block at 12688 with room for the next field somebody adds.
//
// Depth is the cheap axis to give up. A light is culled against the tile
// frustum in x and y first, and the slices only separate lights that already
// overlap on screen; a slice twice as thick puts a few more lights in a few
// more clusters and costs a handful of iterations, where a coarser tile grid
// costs them everywhere.
#define CLUSTER_TILES_X					16
#define CLUSTER_TILES_Y					9
#define CLUSTER_SLICES					16
#define CLUSTER_COUNT					( CLUSTER_TILES_X * CLUSTER_TILES_Y * CLUSTER_SLICES )
#define CLUSTER_MAX_LIGHTS_MASK			256
#define CLUSTER_MASK_WORDS				( CLUSTER_MAX_LIGHTS_MASK / 32 )

// HOW MANY SLICES THE SUN CUTS ITS VIEW INTO.
//
// Four is the number everything else in this field settled on, and the
// reason is the atlas rather than the picture: a block of the atlas is six
// tiles, three across and two down, and four cascades fit in one block with
// two tiles spare. Five would cost a second block - another twenty-four
// megabytes at a tile of 1024 - to hold one more slice, and the fifth slice
// of a practical split covers the part of the view where a shadow is a few
// pixels across.
#define MAX_SUN_CASCADES				4

// ENG-44 (BUG-12): Analytical foot contact grounding AO entries in vkUniformLight_t.
#define MAX_CONTACT_SHADOWS				16

#define VK_DESC_TEXTURE_BASE			VK_DESC_TEXTURE0
#define VK_DESC_FOG_ONLY				VK_DESC_TEXTURE1
#define VK_DESC_FOG_DLIGHT				VK_DESC_TEXTURE1

// uniform binding idx
#define VK_DESC_UNIFORM_MAIN_BINDING		0
#define VK_DESC_UNIFORM_CAMERA_BINDING		1
#define VK_DESC_UNIFORM_LIGHT_BINDING		2
#define VK_DESC_UNIFORM_ENTITY_BINDING		3
#define VK_DESC_UNIFORM_BONES_BINDING		4
#define VK_DESC_UNIFORM_FOGS_BINDING		5
#define VK_DESC_UNIFORM_GLOBAL_BINDING		6
// Number of DYNAMIC uniform bindings on set 0, and therefore the number of
// dynamic offsets handed to vkCmdBindDescriptorSets. The binding below is not
// one of them and must not be counted here.
#define VK_DESC_UNIFORM_COUNT				7

// Depth of the scene as it stood before the transparent surfaces were drawn.
//
// It rides on the uniform set rather than on a set of its own for one reason:
// set 0 is the only index present in EVERY pipeline layout this renderer
// builds. A device that reports the Vulkan minimum drops to four sets and
// loses VK_DESC_FOG_COLLAPSE and VK_DESC_PBR with them, so anything parked at
// the end would be missing exactly where the fallback path runs - and soft
// particles have no business depending on whether normal mapping is on.
//
// A binding is not the scarce resource a set is; this costs nothing.
#define VK_DESC_UNIFORM_SCENE_DEPTH_BINDING	7

// The colour of the scene at the same moment, and taken at the same break for
// the same reason. A liquid surface refracts what is behind it, and what is
// behind it is the frame as it stood before any transparent surface was drawn -
// which is exactly what the resolve point already separates.
#define VK_DESC_UNIFORM_SCENE_COLOR_BINDING	8

// The sky of the map that is loaded, as a cubemap, for surfaces that reflect it.
//
// A reflection off a horizontal surface at a grazing angle mostly leaves the
// screen, so screen-space reflection cannot be the whole answer for water and
// the fallback carries most of the picture. The alternative was a constant
// colour in a uniform, and along a river - where the angle is grazing almost
// everywhere and Fresnel is therefore near one - that constant IS the surface:
// mix( body, sky, fresnel ) resolves to sky and the water comes out a flat
// white sheet. That is what this replaces.
//
// Here rather than on VK_DESC_PBR for the reason the two above are here, plus
// one more: the PBR set is a push descriptor, and until BND-02 it was also
// gated on the fast lighting path, so anything parked there was missing on
// exactly the software rasteriser the bench ran on.
//
// Always written, and written with tr.emptyCubemap when the map has no sky
// faces to gather - a descriptor that points at nothing is not a descriptor.
// liquidSkyTint.w says which of the two it is, because a one-texel black cube
// and a real night sky sample the same way and only one of them is a mistake.
#define VK_DESC_UNIFORM_SKY_CUBE_BINDING	9

// The shadow atlas, for the path that sums every light in one pass.
//
// The one-pass-per-light shader reads it from VK_DESC_TEXTURE2, which is free
// there because that pass binds nothing else to it. The summed path has all
// three texture sets spoken for by the material, so the atlas comes in here -
// for the reason written over the scene depth above, and with more force: a
// device that reports the Vulkan minimum drops to four sets and loses
// VK_DESC_PBR, and the summed path is exactly the path that runs on the
// machines with sets to spare. Set 0 is in every layout this renderer builds.
//
// Always written, with the atlas itself when there is one and the white image
// when there is not - a descriptor that points at nothing is not a descriptor,
// and a set a pipeline names and nobody binds is a validation error and, on
// lavapipe, a segfault in a rasteriser worker.
#define VK_DESC_UNIFORM_SHADOW_BINDING		10
// Blurred screen-space GTAO texture (FX-12): computed from the depth pre-pass
// before the main opaque pass and sampled on ambient/IBL terms only.
#define VK_DESC_UNIFORM_AO_BINDING			11
// Per-frame 3D vegetation & prop instance transforms (MAP-01c, std430 SSBO).
#define VK_DESC_UNIFORM_INSTANCES_BINDING	12
// Per-frame FX billboard/ribbon/fire/weather instances (FX-17, std430 SSBO).
#define VK_DESC_UNIFORM_FX_INSTANCES_BINDING	13
// Per-frame combined vertex morph target deltas (MDL-17, std430 SSBO).
#define VK_DESC_UNIFORM_MORPH_BINDING		14
// 3D world lightgrid volume (ENG-48 / BUG-15): sampled by liquid_frag.tmpl so
// deep water inscatter and shore foam match local scene lighting on all devices.
#define VK_DESC_UNIFORM_LIGHT_VOLUME_BINDING	15
#define VK_DESC_UNIFORM_SAMPLER_COUNT		6
#define VK_DESC_UNIFORM_BINDING_COUNT		16

#ifdef GLSL
    #define STRUCT(content, name) struct name { content };
    #define INT(n)		int n;
    #define UINT(n)		uint n;
    #define FLOAT(n)	float n;
    #define VEC2(n)		vec2 n;
    #define VEC3(n)		vec3 n;
    #define VEC4(n)		vec4 n;
    #define MAT4(n)		mat4 n;
    #define MAT4X3(n)	mat4x3 n;
    #define MAT3X4(n)	mat3x4 n;
    #define UVEC2(n)	uvec2 n;
    #define UVEC3(n)	uvec3 n;
    #define UVEC4(n)	uvec4 n;
	#define IVEC3(n)	ivec3 n;
	#define IVEC4(n)	ivec4 n;
    #define PAD1(n)
    #define PAD2(n)
    #define PAD3(n)
#else
    #define STRUCT(content, name) typedef struct { content } name;
    #define INT(n)		int32_t n;
    #define UINT(n)		unsigned int n;
    #define FLOAT(n)	float n;
    #define VEC2(n)		vec2_t n;
    #define VEC3(n)		vec3_t n;
    #define VEC4(n)		vec4_t n;
    #define MAT4(n)		mat4_t n;
    #define MAT3X4(n)	mat3x4_t n;
    #define UVEC2(n)	unsigned int n[2];
    #define UVEC3(n)	unsigned int n[3];
    #define UVEC4(n)	unsigned int n[4];
	#define IVEC3(n)	ivec3_t n;
	#define IVEC4(n)	ivec4_t n;
    #define PAD1(n)     int n;
    #define PAD2(n)     vec2_t n;
    #define PAD3(n)     vec3_t n;
#endif

// entity
STRUCT (  
    VEC4	( ambientLight )
    VEC4	( directedLight )
    VEC4	( localLightOrigin )
    VEC4	( localViewOrigin )
    MAT4	( modelMatrix )
, vkUniformEntity_t )

// non-vbo entity fallback
STRUCT(
    MAT4(modelMatrix)
, vkEntityMatrix_t)

// bones (MDL-14/MDL-17: 256 bones * 48B + 16B morphMeta = 12304B <= 16384B Vulkan min maxUniformBufferRange)
#define VK_MAX_BONES 256
STRUCT(
    MAT3X4( boneMatrices[VK_MAX_BONES] )
    UVEC4( morphMeta ) // x=ssboBase, y=meshBaseVert, z=meshVertCount (0=off), w=0
, vkUniformBones_t)

// camera
STRUCT(
    VEC4( viewOrigin )
    // World space to clip space: the same matrix the world's own surfaces are
    // drawn with, the y flip included, so a point put through it lands where
    // that point was drawn and its z is the number the depth buffer holds.
    //
    // The whole reason for it being HERE, on a uniform every pipeline binds,
    // rather than in a push constant beside the per-draw mvp: a fragment shader
    // that wants to march a ray through the scene has to project the ray, and
    // the mvp it was drawn with folds in the entity's model matrix. For world
    // geometry the two are the same and for anything on a moving brush model
    // they are not - so a shader marching against the SCENE needs the scene's
    // matrix by name.
    MAT4( worldViewProjection )
, vkUniformCamera_t)

// fog
#define FOG_ENTRY_T(n) vkUniformFogEntry_t n;

STRUCT (  
    VEC4	( plane )
    VEC4	( color )
    FLOAT	( depthToOpaque )
    INT 	( hasPlane )
    PAD2	( pad0 )
, vkUniformFogEntry_t )

STRUCT (  
	INT		        ( num_fogs )
    PAD3	        ( pad0 )
    // Where the map's light grid volume sits in the world, so a fog fragment
    // can turn a position into a texture coordinate. w of the second one is the
    // number of steps the march takes; zero there means no volume on this map
    // and the march is skipped.
    VEC4            ( lightGridOrigin )
    VEC4            ( lightGridScale )
    // P4-3 (ENG-36): Unified post-depth Volumetric Height Fog & Local Light Shafts.
    // heightFogColor:   rgb = linear HDR mist ambient color, w = base density (0 = off)
    // heightFogParams:  x = heightFalloff, y = planeZ, z = startDist, w = maxOpacity [0..1]
    // volumetricParams: x = localLightShaftIntensity (0 = off), y = localLightAnisotropy (HG g),
    //                   z = sunShaftActive (0/1), w = hasLightGrid (0/1)
    // atmosphereParams: x = skyAerialBlend [0..1], y = skyOvercastScatter [0..1],
    //                   z = dlightFogScatter [0..2], w = hasSkyCube (0/1) (P5-9 / ENG-53)
    VEC4            ( heightFogColor )
    VEC4            ( heightFogParams )
    VEC4            ( volumetricParams )
    VEC4            ( atmosphereParams )
    FOG_ENTRY_T     ( fogs[16] )
, vkUniformFog_t )

#undef FOG_ENTRY_T

// surface sprites
STRUCT (  
    VEC2	( fxGrow )
    FLOAT	( fxDuration )
    FLOAT	( fadeStartDistance )
    FLOAT	( fadeEndDistance )
    FLOAT	( fadeScale )
    FLOAT	( wind )
    FLOAT	( windIdle )
    FLOAT	( fxAlphaStart )
    FLOAT	( fxAlphaEnd )
    PAD2	( pad0 )
    // ENG-46 (BUG-14): xyz = unit dominant sun/moon light direction,
    // w = directional shading strength [0..1] (0 = indoor/no sky sun).
    VEC4	( sunLightDir )
, SurfaceSpriteBlock )

// global
STRUCT (  
    VEC4	( matrix )
    VEC4	( offTurb )
, vktcMod_t )

STRUCT (  
    VEC3	( vector0 )
    PAD1    ( pad0 )
    VEC3	( vector1 )
    INT	    ( type )
, vktcGen_t )

#if defined(GLOBAL_SHADER_C) || defined(PER_PIXEL_LIGHTING) || defined(USE_LIGHT_VECTOR) || defined(USE_VBO_MODEL) || defined(IS_REFRACTION_GLSL) || defined(IS_GEN_FRAG_GLSL) || defined(IS_LIQUID_GLSL) || defined(IS_SKY_GLSL)
    #define TCMOD_T(n)          vktcMod_t n;
    #define TCGEN_T(n)          vktcGen_t n;
    #define BUMDLE_T(n)         vkBundle_t n;
    #define DISINTEGRATION_T(n) vkDisintegration_t n;
    #define DEFORM_T(n)         vkDeform_t n;

    STRUCT (  
        VEC4	( baseColor )
        VEC4	( vertColor )
        TCMOD_T	( tcMod )
        TCGEN_T	( tcGen )
        INT	    ( rgbGen )
        INT	    ( alphaGen )
        INT	    ( numTexMods )
        PAD1    ( pad0 )
    , vkBundle_t )

    STRUCT (  
        VEC3	( origin )
        FLOAT	( threshold )
    , vkDisintegration_t )

    STRUCT (  
	    FLOAT	( base )
	    FLOAT	( amplitude )
	    FLOAT	( phase )
	    FLOAT	( frequency )

	    VEC3	( vector )
	    FLOAT	( time )

	    INT		( type )
	    INT		( func )
        PAD2    ( pad0 )
    , vkDeform_t )

    STRUCT (  
        BUMDLE_T            ( bundle[3] )
        DISINTEGRATION_T    ( disintegration )
        DEFORM_T            ( deform )
        FLOAT               ( portalRange )
        INT                 ( disintegrateMode )
        PAD2                ( pad0 )
		VEC4				( specularScale )
		VEC4				( normalScale )
		// refraction: x how far the ray is pushed, y how much of the refracted
		// image replaces the surface, z the highest mip the blur may reach
		// (zero means no blur), w how far apart the colour channels refract.
		VEC4				( refraction )
		// softParticle: x the fade distance in world units (zero means the
		// fade is off), y and z the two numbers that turn a depth buffer value
		// back into view-space Z - Z = z / ( depth + y ) - taken from the
		// projection matrix on the CPU so the shader needs neither zNear nor
		// zFar, w unused.
		VEC4				( softParticle )
		// viewDepth: the two numbers that turn a depth buffer value back into a
		// distance from the eye - dist = y / ( depth + x ) - taken from the
		// projection matrix on the CPU so no shader needs zNear or zFar. z says
		// whether the scene depth texture holds THIS view yet: it is resolved
		// on the way from the surfaces that write depth to the surfaces that
		// only read it, and anything drawn before that point must not read it.
		// w unused.
		//
		// Shared rather than per-effect. Soft particles wanted them first and
		// liquids want the same two, and a second copy under a second name is
		// how two consumers start disagreeing about which projection they are
		// inverting.
		VEC4				( viewDepth )
		// softParticleNear: x how many units in front of the eye a surface is
		// fully faded out (zero means that half is off), y AO frame scale,
		// z HDR emissive glow scale for glow stages (RG-29; zero means 1x),
		// w dffx profile retro pixel grid for 3D VFX sprites (ENG-56; 0 = smooth).
		//
		// The near half of the same effect and a separate number on purpose:
		// the far fade is measured in the gap between two surfaces and the near
		// one in the distance from the camera, so a single distance would be
		// two different quantities wearing one name.
		VEC4				( softParticleNear )
		// Liquid surfaces - water today, and slime, swamp and lava on the same
		// path later, because what differs between them is these numbers and
		// not the technique.
		//
		// liquid:      x time in seconds, y wavelength in units, z speed,
		//              w how steep the procedural normal is.
		// liquidLight: xyz the direction light arrives from, w the specular
		//              exponent.
		// liquidSky:   xyz what the surface reflects at a grazing angle,
		//              w how much of the Fresnel term is applied at all - zero
		//              is the switch that turns the reflection half off without
		//              turning the waves off.
		// liquidBody:  rgb absorption per unit of distance through the body,
		//              w the width of the foam band at the shore in units
		//              (zero turns the foam off).
		// liquidDeep:  rgb the colour the body tends to with depth - what it
		//              adds on its own account, against what survives the trip.
		// liquidFoam:  rgb the colour of the froth, w how much of it is applied.
		VEC4				( liquid )
		VEC4				( liquidLight )
		VEC4				( liquidSky )
		VEC4				( liquidBody )
		VEC4				( liquidDeep )
		VEC4				( liquidFoam )
		// liquidRefract: x how far the sample behind the surface is pushed, in
		//                screen fractions times distance - zero turns it off.
		//                y how far the sample behind the surface is BLURRED at
		//                full murk, in the same units - zero turns it off.
		//                z over how many units of thickness the surface fades
		//                in at the shore - zero turns it off.
		//                w chromatic dispersion strength on refraction (ENG-38).
		VEC4				( liquidRefract )
		// liquidCaustic: x how much of the chromatic caustic web is applied (0 = off),
		//                y caustic chromatic dispersion spread (ENG-38),
		//                z > 0.5 marks explicit waterfall surfaces, w unused.
		VEC4				( liquidCaustic )
		// liquidSkyTint: rgb what the sampled sky is multiplied by before it is
		//                used - the reflection of a bright sky in water is not
		//                as bright as the sky - and w whether there is a sky
		//                cubemap at all: zero means the binding holds the empty
		//                one and the shader must keep liquidSky's constant.
		VEC4				( liquidSkyTint )
		// liquidSsr: x how much of a screen-space reflection is mixed over the
		//            sky where the march finds one - zero turns the march off
		//            and leaves the sky. yzw fallback linear scene light when
		//            the map has no 3D lightgrid volume (ENG-48 / BUG-15).
		VEC4				( liquidSsr )
		// liquidEmissive (VOL-05): rgb HDR self-emission for slime/lava,
		// w emissiveContrast (0 uniform glow, 1 hot cracks between cooled crust).
		VEC4				( liquidEmissive )
		// liquidSunColor (VOL-23/VOL-05): rgb sun highlight colour applied
		// under Fresnel (never brighter than the reflection), w > 0.5 marks
		// opaque molten crust (lava, alpha = 1.0).
		VEC4				( liquidSunColor )
		// liquidRipples (VOL-21): 16-entry ring buffer of surface disturbances
		// (xyz = world origin, w = startTime in seconds; w <= 0 inactive).
		VEC4				( liquidRipples[16] )
		// Physical glass (PBR-60):
		// glassTint:     rgb linear transmission tint, w > 0.5 activates physical
		//                glass mode (w == 0 keeps legacy distortion unchanged).
		// glassParams:   x IOR, y base roughness, z Fresnel scale, w opacity.
		// glassSunDir:   xyz unit vector toward sun, w direct specular scale.
		// glassSunColor: rgb HDR sun color, w > 0.5 when normalMap is bound.
		VEC4				( glassTint )
		VEC4				( glassParams )
		VEC4				( glassSunDir )
		VEC4				( glassSunColor )
		// Per-pixel subsurface scattering (PBR-12): rgb linear scatter tint,
		// w strength (0 disables SSS with zero effect on opaque dielectric/metal).
		VEC4				( sssParams )
		// World-space macro variation anti-tiling (P3-1 / ENG-28):
		// x strength [0..1] (0 = off), y primary inv-period (1/units),
		// z secondary inv-period (1/units), w reserved.
		VEC4				( macroVariation )
		// Procedural sky dome overlays in skycube.frag (SKY-11 + PBR-51):
		// skySunDir:      xyz unit vector toward sun, w disc angular radius (0 = off).
		// skySunColor:    rgb linear HDR sun tint, w corona/aureole strength.
		// skyCloudParams: x coverage (0 = off), y drift time (s), z UV scale,
		//                 w Henyey-Greenstein silver-lining strength.
		VEC4				( skySunDir )
		VEC4				( skySunColor )
		VEC4				( skyCloudParams )
		// 2.5D cylindrical distant horizon rings in skyhorizon.frag (SKY-10):
		// skyHorizonOrigin: xyz scaled camera origin (|xy| < radius), w cylinder radius.
		// skyHorizonParams: x heightOffset, y bandHeight, z fogDensityScale, w hasEmissive.
		// skyHorizonFog:    rgb linear aerial-perspective horizon tint, w Mie rim strength.
		VEC4				( skyHorizonOrigin )
		VEC4				( skyHorizonParams )
		VEC4				( skyHorizonFog )
		// 3D hologram projection in gen_frag.tmpl (CIN-15):
		// hologramParams: x intensity (>0 activates hologram effect), y time (s),
		//                 z scanline frequency, w Fresnel rim strength.
		// hologramColor:  rgb linear cyan tint, w base alpha.
		VEC4				( hologramParams )
		VEC4				( hologramColor )
		// Dynamic PBR material overlays in gen_frag.tmpl (ENG-34):
		// overlayParams: x mode (0=off, 1=shock, 2=protect, 3=absorb, 4=rage/drain,
		//                5=scorch, 6=tech), y intensity [0..1], z time (s), w phase.
		// overlayColor:  rgb linear HDR emissive tint, w Fresnel rim exponent.
		VEC4				( overlayParams )
		VEC4				( overlayColor )
		// Procedural orbital planet sky in skyorbital.frag (SKY-15):
		// skyOrbitalPlanet: xyz center in planet-radius units, w atmo outer radius ratio.
		// skyOrbitalAtmo:   rgb linear Fresnel/Rayleigh tint, w optical thickness (0 = off).
		// skyOrbitalSurfA:  rgb primary surface albedo, w style (0=gas, 1=terrestrial, 2=arid).
		// skyOrbitalSurfB:  rgb secondary surface albedo, w cloud/storm coverage [0..1].
		// skyOrbitalNight:  rgb night-side emissive glow, w axial spin phase (rad).
		// skyOrbitalRing:   xyz unit ring plane normal (len<0.5 off), w outer radius.
		// skyOrbitalExtra:  x ring inner radius, y starfield density, z terminator softness, w unused.
		VEC4				( skyOrbitalPlanet )
		VEC4				( skyOrbitalAtmo )
		VEC4				( skyOrbitalSurfA )
		VEC4				( skyOrbitalSurfB )
		VEC4				( skyOrbitalNight )
		VEC4				( skyOrbitalRing )
		VEC4				( skyOrbitalExtra )
		// Local room IBL sphere parallax (RND-01): xyz = probe origin, w = radius (w <= 0 off).
		VEC4				( cubemapParallax )
		// Dynamic deck alert lighting (RND-01): rgb = linear architectural wash, w = ambient dim [0..0.75] (0 = normal).
		VEC4				( deckAlert )
		// 3D Tactical scan sonar wave (RND-01): origin.xyz + w radius; params.rgb linear tint + w intensity [0..1].
		VEC4				( tacticalScanOrigin )
		VEC4				( tacticalScanParams )
		// Localized ellipsoidal shield impact flare (CIN-03): xyz model-local hit unit dir, w angular spread.
		VEC4				( overlayHitDir )
		// Procedural deep-space nebula & warp starfield streaks in skyorbital.frag (ENV-01):
		// skyWarpParams: xyz unit ship travel axis, w warp speed [0..1] (0 = static starfield).
		// skyNebulaTint: rgb linear galactic nebula tint, w elapsed warp time (s).
		VEC4				( skyWarpParams )
		VEC4				( skyNebulaTint )
    , vkUniformGlobal_t )

    #undef TCMOD_T
    #undef TCGEN_T
    #undef BUMDLE_T
    #undef DISINTEGRATION_T
    #undef DEFORM_T
#endif

// light
#ifdef VK_DLIGHT_GPU
    #define LIGHT_ENTRY_T(n) vkUniformLightEntry_t n;

    STRUCT (  
	    VEC4				( origin )
	    VEC3				( color )
	    FLOAT				( radius )

	    // WHICH PART OF THE ATLAS THIS LIGHT WROTE, and what to compare
	    // against once it is found.
	    //
	    //   x   the slot, plus one. Nought means this light has no shadow -
	    //       either the map is off or the atlas had no room for it - and
	    //       "plus one" is what makes slot zero distinguishable from that.
	    //   y   the near plane the fill used;
	    //   z   the far plane, which is this light's radius. Per light and not
	    //       shared, because a lamp reaching two hundred units and one
	    //       reaching a thousand are two different projections to undo;
	    //   w   the depth bias in WORLD units.
	    VEC4				( shadow )

	    // Procedural Light Cookie / Gobo projection (ENG-34, 48 B -> 96 B std430):
	    // cookieDir:    xyz unit forward axis; w type (0=none, 1=grate, 2=blinds,
	    //               3=fan, 4=caustics, 5=imperial, 6=spot).
	    // cookieRight:  xyz unit orthogonal right axis; w spatial scale.
	    // cookieParams: x outerCos (<-1.5 omni), y innerCos, z animPhase, w contrast.
	    VEC4				( cookieDir )
	    VEC4				( cookieRight )
	    VEC4				( cookieParams )
    , vkUniformLightEntry_t )

    STRUCT (  
	    UINT				( num_lights )
        PAD3                ( pad0 )

	    // xy: one over the atlas width and height. z: the filter radius in
	    // texels, nought for a single tap. w: one over the number of tile rows
	    // in the whole atlas, which is not a constant - the grid grows with
	    // r_shadowMapLights.
	    VEC4				( shadowAtlas )

	    // x: how far along the surface normal the lookup moves, in world units,
	    // before the direction to the light is taken. yzw spare.
	    //
	    // It is the cure for self-shadowing and it is not the same thing as the
	    // depth bias beside it: the bias moves the COMPARISON and darkens
	    // contact, the offset moves the SAMPLE and leaves the contact where it
	    // is. Measured on the bench's fixture, both at zero: two fifths of the
	    // lit floor comes back self-shadowed.
	    //
	    // A whole vector for one number because std140 says so, and the three
	    // spare are cheaper than folding it into a vector whose four components
	    // already mean four things.
	    VEC4				( shadowOffset )

	    // x: which falloff curve a dynamic light uses - see
	    // common/attenuation.glsl and r_dlightFalloff. yzw spare.
	    //
	    // In the LIGHT block and not in the global one, because the pass that
	    // draws one light at a time reads this block too and does not read the
	    // other: one number, one home, and both paths take it from the same
	    // place. That is the whole point of the file it feeds.
	    VEC4				( dlight )

	    // THE SUN, WHICH IS NOT IN THE ARRAY AND CANNOT BE.
	    //
	    // Every entry of light[] is an origin and a radius, and the loop that
	    // reads them early-outs on distance. A sun has neither: it is a
	    // direction that reaches everything, so it is one term outside the
	    // loop with no falloff and no cutoff, and it needs its own two vectors
	    // rather than a flag on an entry that would then have to mean
	    // something different in four places.
	    //
	    // xyz points TOWARDS the sun, the same convention tr.sunDirection uses
	    // and the same one the entity path takes. w is nought when there is no
	    // sun to add - either the map declared none, or r_sunLightWorld is off -
	    // and one when there is, so the shader has a single thing to branch on.
	    VEC4				( sunDirection )

	    // The radiance, already scaled: q3map_sun's colour normalised, times
	    // its intensity token, times r_sunLightWorld, over 255 - so it arrives
	    // in the same units as everything else the shader adds up. w spare.
	    VEC4				( sunColor )

	    // WHERE THE SUN'S CASCADES ARE, one matrix each: world space straight
	    // into that cascade's clip space, with no view matrix in between
	    // because the sun's view IS the cascade.
	    //
	    // Four of them and not a texture, because four matrices is 256 bytes and
	    // a fragment reads at most one of them - and because the SELECTION has
	    // to be able to try each in turn, which is a loop over a small array and
	    // not a lookup.
	    MAT4				( sunCascade[MAX_SUN_CASCADES] )

	    // The depth bias for each cascade, ALREADY DIVIDED by that cascade's own
	    // depth range.
	    //
	    // r_shadowMapBias is a distance in world units on the lamp path, and it
	    // stays one here: each cascade's box is a different thickness, so the
	    // same distance is a different fraction of each, and dividing on the CPU
	    // is four divides a frame instead of one per fragment.
	    VEC4				( sunCascadeBias )

	    // x: the first tile of the sun's block, PLUS ONE. Nought means the sun
	    //    has no shadow at all - r_sunShadow off, no depth format, or no map
	    //    loaded - and plus one is what makes tile zero distinguishable from
	    //    that.
	    // y: how many cascades were actually filled this frame.
	    // z, w: spare.
	    VEC4				( sunShadow )

	    // THE CLUSTER GRID THE MASK BELOW WAS BUILT WITH, or nought for no grid.
	    //
	    // x: the near plane, and the switch. A fragment turns its view depth into
	    //    a slice with this number, so it has to be the one the CPU sliced
	    //    with - a frame built at one near plane and read at another puts the
	    //    fragment in the wrong slice and switches a light off in a straight
	    //    line across the floor. Nought means r_clusteredLights is off and the
	    //    loop runs over every light, exactly as it did before any of this.
	    // y: the far plane the grid ends at, for the same reason.
	    // z, w: spare.
	    //
	    // One field holding a number and a flag, the way sunShadow.x does: the
	    // number is meaningless when the feature is off, so there is nothing for
	    // a second field to say.
	    VEC4				( cluster )

	    // ENG-44 (BUG-12): Dedicated dynamic-only character/prop shadow tile (baked HDR maps)
	    // and analytical foot contact grounding AO slots (352 B -> light[] offset 752).
	    // dynSunParams: x = tileIndex + 1 (0 = off), y = bias / depth, z = strength, w = contactCount.
	    // dynSunDir:    xyz = unit vector toward sun/moon, w = contact AO strength [0..1].
	    // contactShadow[i]: xyz = world feetPos, w = grounding radius in world units.
	    MAT4				( dynSunMatrix )
	    VEC4				( dynSunParams )
	    VEC4				( dynSunDir )
	    VEC4				( contactShadow[MAX_CONTACT_SHADOWS] )

	    LIGHT_ENTRY_T		( light[CLUSTER_MAX_LIGHTS_MASK] )

	    // PBR-59: per-cluster 256-bit light mask in std430 SSBO (8 uint32 words
	    // per cluster, flat [cluster * CLUSTER_MASK_WORDS + word], 73728 B total).
	    // Placed last so frames with clustering off only touch the header+lights
	    // prefix; cluster.x > 0 indicates the full mask was written.
	    UINT				( clusterMask[CLUSTER_COUNT * CLUSTER_MASK_WORDS] )
    , vkUniformLight_t )

    #undef LIGHT_ENTRY_T
#else
    STRUCT (  
	    VEC4				( item )
    , vkUniformLight_t )
#endif

#endif