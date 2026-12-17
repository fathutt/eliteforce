// PHY-12 / MIG-11: Client-side JoltPhysics 3D debris & glass shard renderer
// using procedural faceted 3D .dfo shapes and FX-17 GPU-instanced particles.

#include "cgame/common_headers.h"
#include "cgame/cg_physics_debris.h"
#include "cgame/cg_media.h"
#include "asset/dfw.h"
#include "physics/debris_pool.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace df3::physics;

struct DebrisMedia {
	qhandle_t modelRock = 0;
	qhandle_t modelMetalPlate = 0;
	qhandle_t modelWoodSplinter = 0;
	qhandle_t modelShardTri = 0;
	qhandle_t modelShardQuad = 0;
	qhandle_t modelShardWedge = 0;

	qhandle_t shaderGlass = 0;
	qhandle_t shaderSolidWhite = 0;
	qhandle_t shaderSpark = 0;
	qhandle_t shaderSmoke = 0;
	qhandle_t shaderDust = 0;
	qhandle_t shaderGlint = 0;
	bool registered = false;
};

DebrisPool g_pool;
DebrisMedia g_media;
std::vector<DebrisBounceEvent> g_bounces;
std::vector<refFxInstance_t> g_sparkBatch;
std::vector<refFxInstance_t> g_smokeBatch;
std::vector<refFxInstance_t> g_dustBatch;
std::vector<refFxInstance_t> g_glintBatch;
int64_t g_lastBounceSoundTime = 0;

void EnsureDebrisMedia() {
	if ( g_media.registered ) {
		return;
	}
	g_media.modelRock = cgi_R_RegisterModel( "builtin/debris/rock" );
	g_media.modelMetalPlate = cgi_R_RegisterModel( "builtin/debris/metal_plate" );
	g_media.modelWoodSplinter = cgi_R_RegisterModel( "builtin/debris/wood_splinter" );
	g_media.modelShardTri = cgi_R_RegisterModel( "builtin/debris/shard_tri" );
	g_media.modelShardQuad = cgi_R_RegisterModel( "builtin/debris/shard_quad" );
	g_media.modelShardWedge = cgi_R_RegisterModel( "builtin/debris/shard_wedge" );

	g_media.shaderSolidWhite = cgi_R_RegisterShader( "gfx/effects/solidWhite" );
	g_media.shaderGlass = cgi_R_RegisterShader( "gfx/misc/smallglasschunk1" );
	if ( !g_media.shaderGlass ) {
		g_media.shaderGlass = g_media.shaderSolidWhite;
	}
	g_media.shaderSpark = cgi_R_RegisterShader( "gfx/effects/whiteflare" );
	if ( !g_media.shaderSpark ) {
		g_media.shaderSpark = g_media.shaderSolidWhite;
	}
	g_media.shaderSmoke = cgi_R_RegisterShader( "gfx/effects/alpha_smoke" );
	if ( !g_media.shaderSmoke ) {
		g_media.shaderSmoke = cgi_R_RegisterShader( "gfx/misc/smoke2" );
	}
	g_media.shaderDust = cgi_R_RegisterShader( "gfx/misc/dust" );
	if ( !g_media.shaderDust ) {
		g_media.shaderDust = g_media.shaderSmoke;
	}
	g_media.shaderGlint = cgi_R_RegisterShader( "gfx/effects/whiteflare2" );
	if ( !g_media.shaderGlint ) {
		g_media.shaderGlint = g_media.shaderSpark;
	}
	g_media.registered = true;
}

std::string ExtractMapStem( const char *mapname ) {
	if ( !mapname || !mapname[0] ) {
		return {};
	}
	std::string s( mapname );
	std::replace( s.begin(), s.end(), '\\', '/' );
	const size_t slash = s.find_last_of( '/' );
	if ( slash != std::string::npos ) {
		s = s.substr( slash + 1 );
	}
	const size_t dot = s.find_last_of( '.' );
	if ( dot != std::string::npos ) {
		s = s.substr( 0, dot );
	}
	return s;
}

bool TryLoadDfwCollisionFromVfs( const char *vfsPath ) {
	fileHandle_t fh = 0;
	const int len = cgi_FS_FOpenFile( vfsPath, &fh, FS_READ );
	if ( len <= 0 || !fh ) {
		if ( fh ) {
			cgi_FS_FCloseFile( fh );
		}
		return false;
	}
	std::vector<uint8_t> buf( static_cast<size_t>( len ) );
	const int got = cgi_FS_Read( buf.data(), len, fh );
	cgi_FS_FCloseFile( fh );
	if ( got != len ) {
		return false;
	}

	std::vector<dfw::Model> models;
	dfw::CollisionData coll;
	std::string err;
	if ( !dfw::ReadCollisionBytes( buf.data(), buf.size(), models, coll, err ) ) {
		return false;
	}
	return g_pool.LoadLevelCollision( models, coll );
}

DebrisKind KindFromMaterial( material_t mat ) {
	switch ( mat ) {
	case MAT_GLASS:
		return DebrisKind::GlassShard;
	case MAT_CRATE1:
	case MAT_CRATE2:
		return DebrisKind::Wood;
	case MAT_METAL:
	case MAT_METAL2:
	case MAT_METAL3:
	case MAT_ELEC_METAL:
	case MAT_WHITE_METAL:
	case MAT_GLASS_METAL:
	case MAT_GRATE1:
		return DebrisKind::Metal;
	case MAT_DRK_STONE:
	case MAT_LT_STONE:
	case MAT_GREY_STONE:
		return DebrisKind::Rock;
	default:
		return DebrisKind::Concrete;
	}
}

void TintForMaterial( material_t mat, float outRGBA[4] ) {
	outRGBA[3] = 1.0f;
	switch ( mat ) {
	case MAT_METAL:
	case MAT_ELEC_METAL:
		outRGBA[0] = 0.44f; outRGBA[1] = 0.47f; outRGBA[2] = 0.52f;
		break;
	case MAT_METAL2:
		outRGBA[0] = 0.36f; outRGBA[1] = 0.43f; outRGBA[2] = 0.54f;
		break;
	case MAT_METAL3:
		outRGBA[0] = 0.32f; outRGBA[1] = 0.34f; outRGBA[2] = 0.37f;
		break;
	case MAT_WHITE_METAL:
		outRGBA[0] = 0.78f; outRGBA[1] = 0.80f; outRGBA[2] = 0.82f;
		break;
	case MAT_DRK_STONE:
		outRGBA[0] = 0.35f; outRGBA[1] = 0.30f; outRGBA[2] = 0.25f;
		break;
	case MAT_LT_STONE:
		outRGBA[0] = 0.68f; outRGBA[1] = 0.62f; outRGBA[2] = 0.51f;
		break;
	case MAT_GREY_STONE:
		outRGBA[0] = 0.50f; outRGBA[1] = 0.51f; outRGBA[2] = 0.53f;
		break;
	case MAT_CRATE1:
		outRGBA[0] = 0.66f; outRGBA[1] = 0.54f; outRGBA[2] = 0.34f;
		break;
	case MAT_CRATE2:
		outRGBA[0] = 0.62f; outRGBA[1] = 0.34f; outRGBA[2] = 0.28f;
		break;
	case MAT_GLASS:
	case MAT_GLASS_METAL:
		outRGBA[0] = 0.78f; outRGBA[1] = 0.90f; outRGBA[2] = 0.98f;
		outRGBA[3] = 0.72f;
		break;
	default:
		outRGBA[0] = 0.46f; outRGBA[1] = 0.45f; outRGBA[2] = 0.43f;
		break;
	}
}

void QuatToAxis( const float q[4], vec3_t axis[3] ) {
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	const float xx = x * x, yy = y * y, zz = z * z;
	const float xy = x * y, xz = x * z, yz = y * z;
	const float wx = w * x, wy = w * y, wz = w * z;

	axis[0][0] = 1.0f - 2.0f * ( yy + zz );
	axis[0][1] = 2.0f * ( xy + wz );
	axis[0][2] = 2.0f * ( xz - wy );

	axis[1][0] = 2.0f * ( xy - wz );
	axis[1][1] = 1.0f - 2.0f * ( xx + zz );
	axis[1][2] = 2.0f * ( yz + wx );

	axis[2][0] = 2.0f * ( xz + wy );
	axis[2][1] = 2.0f * ( yz - wx );
	axis[2][2] = 1.0f - 2.0f * ( xx + yy );
}

qhandle_t ModelForShape( DebrisShape shape ) {
	switch ( shape ) {
	case DebrisShape::MetalPlate:   return g_media.modelMetalPlate;
	case DebrisShape::WoodSplinter: return g_media.modelWoodSplinter;
	case DebrisShape::ShardTri:     return g_media.modelShardTri;
	case DebrisShape::ShardQuad:    return g_media.modelShardQuad;
	case DebrisShape::ShardWedge:   return g_media.modelShardWedge;
	case DebrisShape::RockChunk:
	default:                        return g_media.modelRock;
	}
}

inline byte FloatToByte( float v ) {
	const float c = std::clamp( v, 0.0f, 1.0f );
	return static_cast<byte>( c * 255.0f + 0.5f );
}

void PlayBounceSounds() {
	if ( g_bounces.empty() ) {
		return;
	}
	int playedThisFrame = 0;
	for ( const DebrisBounceEvent& ev : g_bounces ) {
		if ( playedThisFrame >= 2 ) {
			break;
		}
		if ( cg.time - g_lastBounceSoundTime < DF3_MsToUs( 45 ) ) {
			break;
		}
		sfxHandle_t sfx = 0;
		if ( ev.kind == DebrisKind::GlassShard ) {
			sfx = cgs.media.glassChunkSound;
		} else if ( ev.kind == DebrisKind::Metal ) {
			sfx = cgs.media.metalBounceSound[Q_irand( 0, 1 )];
		} else if ( ev.kind == DebrisKind::Rock || ev.kind == DebrisKind::Concrete ) {
			sfx = cgs.media.rockBounceSound[Q_irand( 0, 1 )];
		}
		if ( sfx ) {
			vec3_t pos;
			VectorCopy( ev.position, pos );
			cgi_S_StartSound( pos, ENTITYNUM_WORLD, CHAN_AUTO, sfx );
			g_lastBounceSoundTime = cg.time;
			++playedThisFrame;
		}
	}
}

void SubmitFxParticles() {
	g_sparkBatch.clear();
	g_smokeBatch.clear();
	g_dustBatch.clear();
	g_glintBatch.clear();

	const auto& particles = g_pool.Particles();
	for ( const DebrisParticle& pt : particles ) {
		const float lifeFrac = ( pt.lifetimeSec > 1e-4f )
			? std::clamp( pt.ageSec / pt.lifetimeSec, 0.0f, 1.0f )
			: 1.0f;
		const float fade = ( lifeFrac < 0.15f )
			? ( lifeFrac / 0.15f )
			: std::clamp( ( 1.0f - lifeFrac ) / 0.85f, 0.0f, 1.0f );
		const float radius = pt.radius + ( pt.endRadius - pt.radius ) * lifeFrac;

		refFxInstance_t inst{};
		inst.posRadius[0] = pt.position[0];
		inst.posRadius[1] = pt.position[1];
		inst.posRadius[2] = pt.position[2];
		inst.posRadius[3] = std::max( radius, 0.25f );

		inst.color[0] = pt.color[0];
		inst.color[1] = pt.color[1];
		inst.color[2] = pt.color[2];
		inst.color[3] = pt.color[3] * fade;

		inst.fxParams[2] = 1.0f; // stScale

		if ( pt.kind == ParticleKind::Spark ) {
			// FX-17 Mode 3: velocity-aligned streak tail for crisp flying sparks.
			const float tailScale = 0.045f;
			inst.axisOrEnd[0] = pt.position[0] - pt.velocity[0] * tailScale;
			inst.axisOrEnd[1] = pt.position[1] - pt.velocity[1] * tailScale;
			inst.axisOrEnd[2] = pt.position[2] - pt.velocity[2] * tailScale;
			inst.axisOrEnd[3] = std::max( radius * 0.25f, 0.15f );
			inst.fxParams[0] = 3.0f;
			inst.fxParams[1] = -1.0f; // Disable soft-particle fade on sharp sparks
			g_sparkBatch.push_back( inst );
		} else {
			// FX-17 Mode 0: camera-facing soft billboard.
			inst.axisOrEnd[3] = pt.rotationRad;
			inst.fxParams[0] = 0.0f;
			if ( pt.kind == ParticleKind::Glint ) {
				inst.fxParams[1] = -1.0f;
				g_glintBatch.push_back( inst );
			} else if ( pt.kind == ParticleKind::Smoke ) {
				inst.fxParams[1] = 18.0f;
				g_smokeBatch.push_back( inst );
			} else {
				inst.fxParams[1] = 12.0f;
				g_dustBatch.push_back( inst );
			}
		}
	}

	if ( !g_smokeBatch.empty() && g_media.shaderSmoke ) {
		cgi_R_AddFxInstances( g_media.shaderSmoke, g_smokeBatch.data(), static_cast<int>( g_smokeBatch.size() ), 0 );
	}
	if ( !g_dustBatch.empty() && g_media.shaderDust ) {
		cgi_R_AddFxInstances( g_media.shaderDust, g_dustBatch.data(), static_cast<int>( g_dustBatch.size() ), 0 );
	}
	if ( !g_sparkBatch.empty() && g_media.shaderSpark ) {
		cgi_R_AddFxInstances( g_media.shaderSpark, g_sparkBatch.data(), static_cast<int>( g_sparkBatch.size() ), 0 );
	}
	if ( !g_glintBatch.empty() && g_media.shaderGlint ) {
		cgi_R_AddFxInstances( g_media.shaderGlint, g_glintBatch.data(), static_cast<int>( g_glintBatch.size() ), 0 );
	}
}

} // namespace

void CG_PhysicsDebris_Init( const char *mapname ) {
	g_media = DebrisMedia{};
	g_lastBounceSoundTime = 0;

	if ( !g_pool.Init( 256, 1024 ) ) {
		return;
	}
	EnsureDebrisMedia();

	const std::string stem = ExtractMapStem( mapname );
	if ( !stem.empty() ) {
		const std::string levelPath = "level/" + stem + ".dfw";
		if ( !TryLoadDfwCollisionFromVfs( levelPath.c_str() ) ) {
			const std::string mapPath = "maps/" + stem + ".dfw";
			TryLoadDfwCollisionFromVfs( mapPath.c_str() );
		}
	}
}

void CG_PhysicsDebris_Shutdown( void ) {
	g_pool.Shutdown();
	g_bounces.clear();
	g_sparkBatch.clear();
	g_smokeBatch.clear();
	g_dustBatch.clear();
	g_glintBatch.clear();
	g_media = DebrisMedia{};
	g_lastBounceSoundTime = 0;
}

void CG_PhysicsDebris_Reset( void ) {
	g_pool.ClearDynamic();
	g_bounces.clear();
	g_lastBounceSoundTime = 0;
}

void CG_PhysicsDebris_SpawnChunks( const vec3_t origin,
                                   const vec3_t normal,
                                   const vec3_t mins,
                                   const vec3_t maxs,
                                   float speed,
                                   int numChunks,
                                   material_t chunkType,
                                   int customChunk,
                                   float baseScale ) {
	if ( !g_pool.IsInitialized() ) {
		return;
	}
	EnsureDebrisMedia();

	const DebrisKind kind = KindFromMaterial( chunkType );
	float tint[4];
	TintForMaterial( chunkType, tint );

	int32_t customModel = 0;
	if ( customChunk > 0 && customChunk < MAX_MODELS && cgs.model_draw[customChunk] ) {
		customModel = cgs.model_draw[customChunk];
	}

	g_pool.SpawnBreakableChunks(
		origin, normal, mins, maxs,
		speed, numChunks, kind, baseScale,
		customModel, static_cast<int32_t>( chunkType ), tint );
}

void CG_PhysicsDebris_SpawnExplosion( const vec3_t origin,
                                      const vec3_t normal,
                                      float radius,
                                      float intensity,
                                      material_t matType,
                                      bool hotEmbers,
                                      int pieceCount ) {
	if ( !g_pool.IsInitialized() ) {
		return;
	}
	EnsureDebrisMedia();
	const DebrisKind kind = KindFromMaterial( matType );
	g_pool.SpawnExplosionBurst(
		origin, normal, radius, intensity, kind, hotEmbers,
		pieceCount, static_cast<int32_t>( matType ) );
}

void CG_PhysicsDebris_SpawnGlassShatter( const vec3_t verts[4],
                                         const vec3_t normal,
                                         const vec3_t dmgPt,
                                         const vec3_t dmgDir,
                                         float dmgRadius ) {
	if ( !g_pool.IsInitialized() ) {
		return;
	}
	EnsureDebrisMedia();
	float v[4][3];
	for ( int i = 0; i < 4; ++i ) {
		v[i][0] = verts[i][0];
		v[i][1] = verts[i][1];
		v[i][2] = verts[i][2];
	}
	g_pool.SpawnGlassShatter( v, normal, dmgPt, dmgDir, dmgRadius );
}

void CG_PhysicsDebris_UpdateAndRender( void ) {
	if ( !g_pool.IsInitialized() ) {
		return;
	}
	EnsureDebrisMedia();

	const float dt = DF3_UsToSec( cg.frametime );
	if ( dt > 0.0f ) {
		g_pool.Step( dt, &g_bounces );
		PlayBounceSounds();
	}

	// Render physical 3D debris pieces & 3D glass shards.
	const auto& pieces = g_pool.Pieces();
	std::vector<refFxInstance_t> dynamicGlints;

	for ( const DebrisPiece& p : pieces ) {
		if ( !p.active || p.alpha <= 0.01f ) {
			continue;
		}
		qhandle_t model = ( p.customModel > 0 ) ? static_cast<qhandle_t>( p.customModel ) : ModelForShape( p.shape );
		if ( !model ) {
			continue;
		}

		refEntity_t re{};
		re.hModel = model;
		VectorCopy( p.position, re.origin );
		QuatToAxis( p.rotationXYZW, re.axis );

		// Apply 3D non-uniform scale and smooth end-of-life shrink.
		if ( p.customModel > 0 ) {
			const float s = std::max( ( p.scale[0] + p.scale[1] ) * 0.125f, 0.25f ) * p.scaleFade;
			for ( int k = 0; k < 3; ++k ) {
				VectorScale( re.axis[k], s, re.axis[k] );
			}
		} else {
			for ( int k = 0; k < 3; ++k ) {
				VectorScale( re.axis[k], p.scale[k] * p.scaleFade, re.axis[k] );
			}
		}
		re.nonNormalizedAxes = qtrue;

		if ( p.kind == DebrisKind::GlassShard ) {
			// Dynamic Fresnel + top-light specular flash as the 3D shard tumbles.
			vec3_t toCam;
			VectorSubtract( cg.refdef.vieworg, p.position, toCam );
			VectorNormalize( toCam );

			vec3_t faceN;
			QuatToAxis( p.rotationXYZW, re.axis );
			VectorCopy( re.axis[2], faceN );
			for ( int k = 0; k < 3; ++k ) {
				VectorScale( re.axis[k], p.scale[k] * p.scaleFade, re.axis[k] );
			}

			const float ndotv = std::fabs( DotProduct( faceN, toCam ) );
			const float fresnel = std::pow( std::clamp( 1.0f - ndotv, 0.0f, 1.0f ), 2.6f );

			// Half-vector against an overhead fill direction for crisp catching highlights.
			vec3_t halfVec = { toCam[0] + 0.25f, toCam[1] + 0.15f, toCam[2] + 0.95f };
			VectorNormalize( halfVec );
			const float ndoth = std::fabs( DotProduct( faceN, halfVec ) );
			const float spec = std::pow( std::clamp( ndoth, 0.0f, 1.0f ), 18.0f );
			const float glintBoost = std::min( 1.0f, fresnel * 0.45f + spec * 0.95f );

			re.customShader = g_media.shaderGlass;
			re.renderfx |= RF_FORCE_ENT_ALPHA | RF_RGB_TINT;
			re.shaderRGBA[0] = FloatToByte( p.tintRGBA[0] + glintBoost * 0.35f );
			re.shaderRGBA[1] = FloatToByte( p.tintRGBA[1] + glintBoost * 0.25f );
			re.shaderRGBA[2] = FloatToByte( p.tintRGBA[2] + glintBoost * 0.18f );
			re.shaderRGBA[3] = FloatToByte( std::clamp( p.alpha + glintBoost * 0.22f, 0.0f, 0.95f ) );
			cgi_R_AddRefEntityToScene( &re );

			// Emit a sharp additive FX-17 glint right on the shard when catching specular light.
			if ( spec > 0.58f && p.bodySpawned ) {
				refFxInstance_t gl{};
				gl.posRadius[0] = p.position[0];
				gl.posRadius[1] = p.position[1];
				gl.posRadius[2] = p.position[2];
				gl.posRadius[3] = std::max( p.scale[0], p.scale[1] ) * ( 0.65f + spec * 0.75f ) * p.scaleFade;
				gl.color[0] = 0.90f;
				gl.color[1] = 0.97f;
				gl.color[2] = 1.00f;
				gl.color[3] = ( spec - 0.55f ) * 2.1f * p.alpha;
				gl.fxParams[0] = 0.0f;
				gl.fxParams[1] = -1.0f;
				gl.fxParams[2] = 1.0f;
				dynamicGlints.push_back( gl );
			}
		} else {
			// Solid 3D rock/metal/wood debris with optional cooling explosion heat glow.
			float r = p.tintRGBA[0];
			float g = p.tintRGBA[1];
			float b = p.tintRGBA[2];
			if ( p.heat > 0.02f ) {
				r = r * ( 1.0f - p.heat ) + 1.00f * p.heat;
				g = g * ( 1.0f - p.heat ) + 0.48f * p.heat;
				b = b * ( 1.0f - p.heat ) + 0.12f * p.heat;
				re.renderfx |= RF_RGB_TINT;
			} else if ( p.customModel <= 0 ) {
				re.renderfx |= RF_RGB_TINT;
			}
			if ( p.alpha < 0.99f ) {
				re.renderfx |= RF_FORCE_ENT_ALPHA;
			}
			re.shaderRGBA[0] = FloatToByte( r );
			re.shaderRGBA[1] = FloatToByte( g );
			re.shaderRGBA[2] = FloatToByte( b );
			re.shaderRGBA[3] = FloatToByte( p.alpha );
			cgi_R_AddRefEntityToScene( &re );
		}
	}

	if ( !dynamicGlints.empty() && g_media.shaderGlint ) {
		cgi_R_AddFxInstances( g_media.shaderGlint, dynamicGlints.data(), static_cast<int>( dynamicGlints.size() ), 0 );
	}

	SubmitFxParticles();
}
