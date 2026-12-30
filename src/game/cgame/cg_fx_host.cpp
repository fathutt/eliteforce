/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/game/cgame/cg_fx_host.h"
#include "src/game/cgame/cg_fx_policy.h"
#include "src/game/cgame/cg_ragdoll.h"

#include "core/q_shared.h"
#include "dffx/dffx_curve.h"
#include "dffx/dffx_parser.h"
#include "core/render_types.h"
#include "src/server/hz_asset_bridge.h"
#include "src/server/hz_diag.h"
#include "src/server/hz_fx_bridge.h"
#include "src/server/hz_server.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

const hz_sv::PlayerSnapshot &CG_GetFramePlayerSnapshot();

namespace cg_fx {

namespace {

std::string LowerAscii( std::string_view s ) {
	std::string out;
	out.reserve( s.size() );
	for ( char ch : s ) {
		out.push_back( ch == '\\' ? '/' : static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) ) );
	}
	return out;
}

std::string NormalizeShaderKey( std::string_view raw ) {
	std::string key = LowerAscii( raw );
	auto stripExt = [&]( const char *ext ) {
		const size_t n = std::strlen( ext );
		if ( key.size() > n && key.compare( key.size() - n, n, ext ) == 0 ) {
			key.resize( key.size() - n );
		}
	};
	stripExt( ".spr" );
	stripExt( ".tga" );
	stripExt( ".png" );
	stripExt( ".dds" );
	return key;
}

std::string NormalizeModelKey( std::string_view raw ) {
	if ( raw.empty() ) return {};
	if ( raw[0] == '*' ) return std::string( raw );
	std::string s = LowerAscii( raw );
	if ( s.rfind( "models/", 0 ) == 0 ) s.erase( 0, 7 );
	else if ( s.rfind( "model/", 0 ) == 0 ) s.erase( 0, 6 );
	auto stripExt = [&]( const char *ext ) {
		const size_t n = std::strlen( ext );
		if ( s.size() > n && s.compare( s.size() - n, n, ext ) == 0 ) {
			s.resize( s.size() - n );
		}
	};
	stripExt( ".tik" );
	stripExt( ".dfo" );
	stripExt( ".dfscript" );
	stripExt( ".tan" );
	stripExt( ".skb" );
	stripExt( ".skm" );
	return "model/" + s + ".dfo";
}

void MulAxis3x3( const float a[3][3], const float b[3][3], float out[3][3] ) {
	for ( int r = 0; r < 3; ++r ) {
		for ( int c = 0; c < 3; ++c ) {
			out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
		}
	}
}

void TransformByAxis( const float localPt[3], const float origin[3], const float axis[3][3], float scale, float out[3] ) {
	for ( int c = 0; c < 3; ++c ) {
		out[c] = origin[c] + ( localPt[0] * axis[0][c] + localPt[1] * axis[1][c] + localPt[2] * axis[2][c] ) * scale;
	}
}

void BuildBasisFromNormal( const dffx::Vec3 &nIn, float outAxis[3][3] ) {
	vec3_t n = { nIn.x, nIn.y, nIn.z };
	if ( VectorNormalize( n ) < 1e-4f ) {
		n[0] = 0.0f; n[1] = 0.0f; n[2] = 1.0f;
	}
	vec3_t upRef = { 0.0f, 0.0f, 1.0f };
	if ( std::fabs( n[2] ) > 0.95f ) {
		upRef[0] = 1.0f; upRef[1] = 0.0f; upRef[2] = 0.0f;
	}
	vec3_t left, up;
	CrossProduct( upRef, n, left );
	VectorNormalize( left );
	CrossProduct( n, left, up );
	VectorNormalize( up );
	VectorCopy( n, outAxis[0] );
	VectorCopy( left, outAxis[1] );
	VectorCopy( up, outAxis[2] );
}

std::vector<std::string_view> SplitPipeMeta( std::string_view meta ) {
	std::vector<std::string_view> parts;
	size_t pos = 0;
	while ( pos <= meta.size() ) {
		const size_t bar = meta.find( '|', pos );
		if ( bar == std::string_view::npos ) {
			parts.push_back( meta.substr( pos ) );
			break;
		}
		parts.push_back( meta.substr( pos, bar - pos ) );
		pos = bar + 1;
	}
	return parts;
}

std::vector<std::pair<int32_t, uint8_t>> gVacuumMatMode;
bool gInVacuum = false;
int64_t gLastVacuumQueryUs = -1;

uint8_t ClassifyVacuumMaterialKey( std::string_view key ) {
	const bool isProtected =
		key.find( "spark" ) != std::string_view::npos ||
		key.find( "elec" ) != std::string_view::npos ||
		key.find( "arc" ) != std::string_view::npos ||
		key.find( "phaser" ) != std::string_view::npos ||
		key.find( "beam" ) != std::string_view::npos ||
		key.find( "flare" ) != std::string_view::npos ||
		key.find( "glow" ) != std::string_view::npos ||
		key.find( "flash" ) != std::string_view::npos ||
		key.find( "energy" ) != std::string_view::npos ||
		key.find( "shield" ) != std::string_view::npos ||
		key.find( "trans" ) != std::string_view::npos;
	if ( key.find( "vapor" ) != std::string_view::npos ||
		 key.find( "steam" ) != std::string_view::npos ||
		 key.find( "cryo" ) != std::string_view::npos ||
		 key.find( "airleak" ) != std::string_view::npos ) {
		return 2; // Cold vapor
	}
	if ( key.find( "spark" ) != std::string_view::npos ||
		 key.find( "elec" ) != std::string_view::npos ||
		 key.find( "arc" ) != std::string_view::npos ) {
		return 3; // Cold spark
	}
	if ( !isProtected &&
		 ( key.find( "fire" ) != std::string_view::npos ||
		   key.find( "flame" ) != std::string_view::npos ||
		   key.find( "smoke" ) != std::string_view::npos ||
		   key.find( "burn" ) != std::string_view::npos ||
		   key.find( "ember" ) != std::string_view::npos ||
		   key.find( "ash" ) != std::string_view::npos ||
		   key.find( "blastcloud" ) != std::string_view::npos ) ) {
		return 1; // Suppress fire/smoke in vacuum
	}
	return 0;
}

uint8_t LookupVacuumMatMode( int32_t handle ) {
	for ( const auto &kv : gVacuumMatMode ) {
		if ( kv.first == handle ) return kv.second;
	}
	return 0;
}

} // namespace

// ---------------------------------------------------------------------------
// HazardDffxHost

void HazardDffxHost::Configure( const FxHostCallbacks &cb, int32_t whiteShaderHandle ) {
	cb_ = cb;
	whiteShader_ = whiteShaderHandle;
	ClearCaches();
}

void HazardDffxHost::SetServerContext( hz_sv::HazardServer *sv, const std::vector<hz_sv::EntitySnapshot> *ents ) {
	sv_ = sv;
	ents_ = ents;
	if ( sv_ && ( gLastVacuumQueryUs < 0 || gLastVacuumQueryUs != nowUs_ ) ) {
		gLastVacuumQueryUs = nowUs_;
		const hz_sv::PlayerSnapshot &ps = CG_GetFramePlayerSnapshot();
		gInVacuum = ( ps.valid && ps.inVacuum );
	}
}

void HazardDffxHost::SetViewState( const dffx::ViewState &vs, int64_t nowUs ) {
	viewState_ = vs;
	nowUs_ = nowUs;
}

void HazardDffxHost::RegisterEntityPose(
	int32_t entityId, int32_t modelIndex, int32_t anim, int32_t frame,
	int32_t torsoAnim, int32_t torsoFrame, const float origin[3], const float axis[3][3], float scale )
{
	TrackedEntityPose pose{};
	pose.modelIndex = modelIndex;
	pose.anim = anim;
	pose.frame = frame;
	pose.torsoAnim = torsoAnim;
	pose.torsoFrame = torsoFrame;
	std::memcpy( pose.origin, origin, sizeof( float ) * 3 );
	std::memcpy( pose.axis, axis, sizeof( float ) * 9 );
	pose.scale = ( scale > 0.0f ) ? scale : 1.0f;
	pose.lastSeenUs = nowUs_;

	for ( auto &kv : entityPoses_ ) {
		if ( kv.first == entityId ) {
			kv.second = pose;
			return;
		}
	}
	entityPoses_.emplace_back( entityId, pose );
}

void HazardDffxHost::PruneEntityPoses( int64_t nowUs, int64_t maxAgeUs ) {
	for ( size_t i = 0; i < entityPoses_.size(); ) {
		if ( nowUs - entityPoses_[i].second.lastSeenUs > maxAgeUs ) {
			entityPoses_[i] = entityPoses_.back();
			entityPoses_.pop_back();
		} else {
			++i;
		}
	}
}

void HazardDffxHost::ClearCaches() {
	materialCache_.clear();
	gVacuumMatMode.clear();
	gInVacuum = false;
	gLastVacuumQueryUs = -1;
	modelCache_.clear();
	modelScaleCache_.clear();
	soundCache_.clear();
	entityPoses_.clear();
	submittedFxThisFrame_ = 0;
	beamLightsThisFrame_ = 0;
}

void HazardDffxHost::BeginFrameSubmitBudget() {
	submittedFxThisFrame_ = 0;
	beamLightsThisFrame_ = 0;
}

float HazardDffxHost::GetModelDefScale( int32_t modelHandle ) const {
	for ( const auto &kv : modelScaleCache_ ) {
		if ( kv.first == modelHandle ) return kv.second;
	}
	return 1.0f;
}

int32_t HazardDffxHost::ResolveMaterialHandle( std::string_view rawName ) {
	if ( rawName.empty() ) return 0;
	const std::string key = NormalizeShaderKey( rawName );
	for ( const auto &kv : materialCache_ ) {
		if ( kv.first == key ) return kv.second;
	}
	const int32_t h = cb_.registerShader ? cb_.registerShader( key ) : 0;
	materialCache_.emplace_back( key, h );
	if ( h > 0 ) {
		const uint8_t vMode = ClassifyVacuumMaterialKey( key );
		if ( vMode != 0 ) {
			gVacuumMatMode.emplace_back( h, vMode );
		}
	}
	return h;
}

int32_t HazardDffxHost::ResolveModelHandle( std::string_view rawPath ) {
	if ( rawPath.empty() ) return 0;
	const std::string key = NormalizeModelKey( rawPath );
	for ( const auto &kv : modelCache_ ) {
		if ( kv.first == key ) return kv.second;
	}
	const int32_t h = cb_.registerModel ? cb_.registerModel( key ) : 0;
	modelCache_.emplace_back( key, h );
	if ( h > 0 ) {
		float mScale = 1.0f;
		// Parse child model .dfscript `scale:` (e.g. fx-sphere-idryllphoton scale 0.75).
		std::string dfPath = key;
		if ( dfPath.size() > 4 && dfPath.compare( dfPath.size() - 4, 4, ".dfo" ) == 0 ) {
			dfPath.replace( dfPath.size() - 4, 4, ".dfscript" );
			std::string txt;
			if ( ReadTextFile( dfPath, txt ) ) {
				const size_t pos = txt.find( "scale:" );
				if ( pos != std::string::npos ) {
					const float parsed = std::strtof( txt.c_str() + pos + 6, nullptr );
					if ( parsed > 1e-4f && parsed < 100.0f ) mScale = parsed;
				}
			}
		}
		modelScaleCache_.emplace_back( h, mScale );
	}
	return h;
}

int32_t HazardDffxHost::ResolveSoundHandle( std::string_view rawPath ) {
	if ( rawPath.empty() ) return 0;
	const std::string key = LowerAscii( rawPath );
	for ( const auto &kv : soundCache_ ) {
		if ( kv.first == key ) return kv.second;
	}
	const int32_t h = cb_.registerSound ? cb_.registerSound( key ) : 0;
	soundCache_.emplace_back( key, h );
	return h;
}

dffx::MaterialHandle HazardDffxHost::RegisterMaterial( std::string_view name ) {
	return ResolveMaterialHandle( name );
}

dffx::ModelHandle HazardDffxHost::RegisterModel( std::string_view name ) {
	return ResolveModelHandle( name );
}

dffx::SoundHandle HazardDffxHost::RegisterSound( std::string_view name ) {
	return ResolveSoundHandle( name );
}

bool HazardDffxHost::ReadTextFile( std::string_view path, std::string &outText ) {
	outText.clear();
	hz_sv::HazardServer *sv = sv_ ? sv_ : hz_sv::ActiveServer();
	if ( !sv || path.empty() ) return false;
	std::vector<uint8_t> bytes;
	const std::string pStr( path );
	if ( !sv->ReadVfsFile( pStr, bytes ) || bytes.empty() ) {
		return false;
	}
	outText.assign( reinterpret_cast<const char *>( bytes.data() ), bytes.size() );
	return true;
}

bool HazardDffxHost::ResolveSocket( int32_t entityId, int32_t /*modelSlot*/, int32_t socketId,
	dffx::Vec3 &outOrigin, dffx::Mat3 &outAxis )
{
	if ( !sv_ ) return false;
	const TrackedEntityPose *pose = nullptr;
	for ( const auto &kv : entityPoses_ ) {
		if ( kv.first == entityId ) {
			pose = &kv.second;
			break;
		}
	}
	if ( !pose ) return false;

	outOrigin = dffx::Vec3( pose->origin );
	outAxis = dffx::Mat3::FromFloat3x3( pose->axis );

	if ( socketId < 0 ) {
		return true;
	}
	float tagOrg[3], tagAxis[3][3];
	if ( !hz_sv::EvaluateModelTagByIndex( *sv_, pose->modelIndex, pose->anim & 0x1FF, pose->frame & 0x1FFF,
			socketId, pose->scale, nullptr, 0,
			( pose->torsoAnim & 0x1FF ) > 0, pose->torsoAnim & 0x1FF, pose->torsoFrame & 0x1FFF,
			nullptr, 0, tagOrg, tagAxis ) ) {
		return true;
	}
	float worldOrg[3];
	TransformByAxis( tagOrg, pose->origin, pose->axis, 1.0f, worldOrg );
	float worldAxis[3][3];
	MulAxis3x3( tagAxis, pose->axis, worldAxis );
	outOrigin = dffx::Vec3( worldOrg );
	outAxis = dffx::Mat3::FromFloat3x3( worldAxis );
	return true;
}

bool HazardDffxHost::GetEntityOrigin( int32_t entityId, dffx::Vec3 &outOrigin ) {
	for ( const auto &kv : entityPoses_ ) {
		if ( kv.first == entityId ) {
			outOrigin = dffx::Vec3( kv.second.origin );
			return true;
		}
	}
	return false;
}

dffx::ViewState HazardDffxHost::GetViewState() {
	return viewState_;
}

void HazardDffxHost::TraceWorld( const dffx::Vec3 &start, const dffx::Vec3 &mins, const dffx::Vec3 &maxs,
	const dffx::Vec3 &end, int32_t skipEntity, bool hitModels, dffx::TraceResult &out )
{
	out = dffx::TraceResult{};
	out.fraction = 1.0f;
	out.endPos = end;
	out.planeNormal = { 0.0f, 0.0f, 1.0f };

	const float s[3] = { start.x, start.y, start.z };
	const float e[3] = { end.x, end.y, end.z };
	const float delta[3] = { e[0] - s[0], e[1] - s[1], e[2] - s[2] };
	const float distSq = delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2];
	if ( distSq < 1e-6f ) {
		return;
	}
	const float dist = std::sqrt( distSq );
	const float invDist = 1.0f / dist;
	const float dir[3] = { delta[0] * invDist, delta[1] * invDist, delta[2] * invDist };

	// 1. JoltPhysics static world raycast when available (DF3_Physics_EnsureReady).
	if ( cb_.raycast ) {
		PhysicsRayHit ph{};
		if ( cb_.raycast( s, dir, dist, ph ) && ph.hit && ph.fraction < out.fraction ) {
			out.fraction = std::clamp( ph.fraction, 0.0f, 1.0f );
			out.endPos = dffx::Vec3( ph.position );
			out.planeNormal = dffx::Vec3( ph.normal );
		}
	}

	// 2. Fallback / refinement against HazardServer BSP ColMesh & moving bmodel doors/entities.
	if ( sv_ && sv_->IsMapLoaded() ) {
		const float mn[3] = { mins.x, mins.y, mins.z };
		const float mx[3] = { maxs.x, maxs.y, maxs.z };
		hz_sv::TraceHit hit;
		hit.fraction = out.fraction;
		sv_->World().TraceSubModel( s, mn, mx, e, 0, 1 | ( 1 << 19 ), nullptr, nullptr, hit );
		if ( hit.fraction < out.fraction ) {
			out.fraction = hit.fraction;
			out.endPos = { s[0] + hit.fraction * delta[0], s[1] + hit.fraction * delta[1], s[2] + hit.fraction * delta[2] };
			out.planeNormal = dffx::Vec3( hit.planeNormal );
			out.startSolid = hit.startsolid;
			out.allSolid = hit.allsolid;
		}

		if ( hitModels && ents_ ) {
			for ( const auto &ent : *ents_ ) {
				if ( ent.hidden || ent.number == skipEntity || ( ent.renderfx & ( ( 1 << 13 ) | ( 1 << 7 ) ) ) ) {
					continue;
				}
				if ( ent.bmodel && ent.modelPath.size() >= 2 && ent.modelPath[0] == '*' ) {
					const int subIdx = std::atoi( ent.modelPath.c_str() + 1 );
					if ( subIdx > 0 ) {
						hz_sv::TraceHit bh;
						bh.fraction = out.fraction;
						sv_->World().TraceSubModel( s, mn, mx, e, subIdx, 1 | ( 1 << 19 ), ent.origin, ent.angles, bh );
						if ( bh.fraction < out.fraction ) {
							out.fraction = bh.fraction;
							out.endPos = { s[0] + bh.fraction * delta[0], s[1] + bh.fraction * delta[1], s[2] + bh.fraction * delta[2] };
							out.planeNormal = dffx::Vec3( bh.planeNormal );
							out.entityNum = ent.number;
						}
					}
				} else if ( !ent.bmodel && ent.parent == hz_sv::kEntityNumNone && ent.modelIndex > 0 && ent.number > 0 ) {
					float mdMin[3], mdMax[3];
					if ( hz_sv::ModelStaticBounds( *sv_, ent.modelIndex, mdMin, mdMax ) ) {
						const float sc = ( ent.scale > 0.0f ) ? ent.scale : 1.0f;
						float tMin = 0.0f, tMax = out.fraction;
						int hitAxis = -1;
						float hitSign = 1.0f;
						bool missed = false;
						for ( int a = 0; a < 3; ++a ) {
							const float bMin = ent.origin[a] + mdMin[a] * sc;
							const float bMax = ent.origin[a] + mdMax[a] * sc;
							if ( std::fabs( delta[a] ) < 1e-6f ) {
								if ( s[a] < bMin || s[a] > bMax ) { missed = true; break; }
							} else {
								const float inv = 1.0f / delta[a];
								float t0 = ( bMin - s[a] ) * inv;
								float t1 = ( bMax - s[a] ) * inv;
								float sgn = ( inv >= 0.0f ) ? -1.0f : 1.0f;
								if ( t0 > t1 ) { std::swap( t0, t1 ); sgn = -sgn; }
								if ( t0 > tMin ) {
									tMin = t0;
									hitAxis = a;
									hitSign = sgn;
								}
								tMax = std::min( tMax, t1 );
								if ( tMin > tMax ) { missed = true; break; }
							}
						}
						if ( !missed && tMin > 0.001f && tMin < out.fraction ) {
							out.fraction = tMin;
							out.endPos = { s[0] + tMin * delta[0], s[1] + tMin * delta[1], s[2] + tMin * delta[2] };
							out.entityNum = ent.number;
							if ( hitAxis >= 0 ) {
								float norm[3] = { 0.0f, 0.0f, 0.0f };
								norm[hitAxis] = hitSign;
								out.planeNormal = dffx::Vec3( norm );
							}
						}
					}
				}
			}
		}
	}
}

uint32_t HazardDffxHost::PointContents( const dffx::Vec3 & /*pos*/ ) {
	return 0;
}

void HazardDffxHost::GetWindVector( const dffx::Vec3 & /*pos*/, dffx::Vec3 &outWind ) {
	outWind = dffx::Vec3{};
}

void HazardDffxHost::SubmitBillboard( const dffx::BillboardDraw &draw ) {
	const int32_t sh = ( draw.material > 0 ) ? draw.material : whiteShader_;
	if ( sh <= 0 ) return;
	const uint8_t vacMode = gInVacuum ? LookupVacuumMatMode( sh ) : 0;
	if ( gInVacuum && ( vacMode == 1 || draw.erosion > 0.05f || ( draw.blackbody > 0.05f && vacMode == 0 ) ) ) {
		return; // ZEROG-01: suppress flame/smoke billboards in vacuum
	}

	const bool useAlpha = ( draw.flags & dffx::prim_flags::kUseAlpha ) != 0u;
	const float a = useAlpha ? std::clamp( draw.color.a, 0.0f, 1.0f ) : 1.0f;
	if ( a <= 0.002f ) return;

	// RND-01: GPU-instanced SSBO path (32,768 budget, HDR bloom, flipbook, soft depth-fade).
	if ( cb_.addFxInstances ) {
		const auto bm = df3::cgame::BuildBillboardShaderMode(
			draw.blackbody, draw.innerGlow, draw.erosion, vacMode, gInVacuum );
		refFxInstance_t inst{};
		inst.posRadius[0] = draw.origin.x;
		inst.posRadius[1] = draw.origin.y;
		inst.posRadius[2] = draw.origin.z;
		inst.posRadius[3] = std::max( 0.5f, draw.radius );
		inst.axisOrEnd[3] = draw.rotationDeg * ( 3.14159265f / 180.0f );
		inst.color[0] = std::max( 0.0f, draw.color.r );
		inst.color[1] = std::max( 0.0f, draw.color.g );
		inst.color[2] = std::max( 0.0f, draw.color.b );
		inst.color[3] = a;
		inst.fxParams[0] = static_cast<float>( static_cast<uint32_t>( RFX_MODE_BILLBOARD ) | bm.modeAndFlags );
		inst.fxParams[1] = dffx::ComputeSoftParticleDist( RFX_MODE_BILLBOARD, inst.posRadius[3], draw.softDistance );
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = static_cast<float>( nowUs_ % 3600000000LL ) * 1e-6f;
		if ( draw.flipbookCols > 1u || draw.flipbookRows > 1u ) {
			const uint32_t cols = std::min<uint32_t>( draw.flipbookCols, 255u );
			const uint32_t rows = std::min<uint32_t>( draw.flipbookRows, 255u );
			inst.fireParams[0] = static_cast<float>( cols + rows * 256u );
			inst.fireParams[1] = draw.flipbookFrame;
		}
		inst.fireParams[2] = bm.fireParamZ;
		inst.fireParams[3] = std::max( 0.0f, draw.distortion );
		int32_t flags = 0;
		if ( draw.flags & dffx::prim_flags::kDepthHack ) flags |= RFX_FLAG_DEPTH_HACK;
		if ( draw.portal ) flags |= RFX_FLAG_PORTAL;
		cb_.addFxInstances( sh, &inst, 1, flags );
		return;
	}

	if ( !cb_.addRefEntity ) return;
	if ( !df3::cgame::AllowFxRefEntity( submittedFxThisFrame_ ) ) return;
	++submittedFxThisFrame_;

	refEntity_t re{};
	re.reType = RT_SPRITE;
	re.customShader = sh;
	draw.origin.CopyTo( re.origin );
	re.radius = std::max( 0.5f, draw.radius );
	re.rotation = draw.rotationDeg;

	const float mul = useAlpha ? a : 1.0f;
	re.shaderRGBA[0] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.r * mul * 255.0f ), 0, 255 ) );
	re.shaderRGBA[1] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.g * mul * 255.0f ), 0, 255 ) );
	re.shaderRGBA[2] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.b * mul * 255.0f ), 0, 255 ) );
	re.shaderRGBA[3] = static_cast<byte>( std::clamp( static_cast<int>( a * 255.0f ), 0, 255 ) );
	if ( draw.flags & dffx::prim_flags::kDepthHack ) {
		re.renderfx |= RF_DEPTHHACK;
	}
	cb_.addRefEntity( &re );
}

void HazardDffxHost::SubmitOrientedQuad( const dffx::OrientedQuadDraw &draw ) {
	const int32_t sh = ( draw.material > 0 ) ? draw.material : whiteShader_;
	if ( sh <= 0 ) return;
	if ( gInVacuum && LookupVacuumMatMode( sh ) == 1 ) {
		return;
	}

	const bool useAlpha = ( draw.flags & dffx::prim_flags::kUseAlpha ) != 0u;
	const float a = useAlpha ? std::clamp( draw.color.a, 0.0f, 1.0f ) : 1.0f;
	if ( a <= 0.002f ) return;

	if ( cb_.addFxInstances ) {
		refFxInstance_t inst{};
		inst.posRadius[0] = draw.origin.x;
		inst.posRadius[1] = draw.origin.y;
		inst.posRadius[2] = draw.origin.z;
		inst.posRadius[3] = std::max( 0.5f, draw.radius );
		inst.axisOrEnd[0] = draw.normal.x;
		inst.axisOrEnd[1] = draw.normal.y;
		inst.axisOrEnd[2] = draw.normal.z;
		inst.axisOrEnd[3] = draw.rotationDeg * ( 3.14159265f / 180.0f );
		inst.color[0] = std::max( 0.0f, draw.color.r );
		inst.color[1] = std::max( 0.0f, draw.color.g );
		inst.color[2] = std::max( 0.0f, draw.color.b );
		inst.color[3] = a;
		inst.fxParams[0] = static_cast<float>( RFX_MODE_ORIENTED_QUAD );
		inst.fxParams[1] = -1.0f;
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = static_cast<float>( nowUs_ % 3600000000LL ) * 1e-6f;
		int32_t flags = 0;
		if ( draw.flags & dffx::prim_flags::kDepthHack ) flags |= RFX_FLAG_DEPTH_HACK;
		if ( draw.portal ) flags |= RFX_FLAG_PORTAL;
		cb_.addFxInstances( sh, &inst, 1, flags );
		return;
	}

	if ( !cb_.addRefEntity ) return;
	if ( !df3::cgame::AllowFxRefEntity( submittedFxThisFrame_ ) ) return;
	++submittedFxThisFrame_;

	refEntity_t re{};
	re.reType = RT_ORIENTED_QUAD;
	re.customShader = sh;
	draw.origin.CopyTo( re.origin );
	BuildBasisFromNormal( draw.normal, re.axis );
	re.radius = std::max( 0.5f, draw.radius );
	re.rotation = draw.rotationDeg;

	const float mul = useAlpha ? a : 1.0f;
	re.shaderRGBA[0] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.r * mul * 255.0f ), 0, 255 ) );
	re.shaderRGBA[1] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.g * mul * 255.0f ), 0, 255 ) );
	re.shaderRGBA[2] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.b * mul * 255.0f ), 0, 255 ) );
	re.shaderRGBA[3] = static_cast<byte>( std::clamp( static_cast<int>( a * 255.0f ), 0, 255 ) );
	cb_.addRefEntity( &re );
}

void HazardDffxHost::SubmitLine( const dffx::LineDraw &draw ) {
	const int32_t sh = ( draw.material > 0 ) ? draw.material : whiteShader_;
	if ( sh <= 0 ) return;

	const float a = ( ( draw.flags & dffx::prim_flags::kUseAlpha ) != 0u )
		? std::clamp( draw.color.a, 0.0f, 1.0f )
		: 1.0f;
	if ( a <= 0.005f ) return;

	// RND-01 / FX-02: GPU-instanced VelocityStreak (sparks) or EnergyBeam (phasers).
	if ( cb_.addFxInstances ) {
		const float dx = draw.end.x - draw.start.x;
		const float dy = draw.end.y - draw.start.y;
		const float dz = draw.end.z - draw.start.z;
		if ( dx * dx + dy * dy + dz * dz < 0.25f ) return;

		const uint8_t vacMode = gInVacuum ? LookupVacuumMatMode( sh ) : 0;
		const auto lm = df3::cgame::BuildLineShaderMode(
			draw.velocityStreak, draw.widthStart, draw.widthEnd, vacMode, gInVacuum );
		const float stScale = ( draw.stScale > 0.001f ) ? draw.stScale : 1.0f;

		refFxInstance_t inst{};
		inst.posRadius[0] = draw.start.x;
		inst.posRadius[1] = draw.start.y;
		inst.posRadius[2] = draw.start.z;
		inst.posRadius[3] = lm.widthStart;
		inst.axisOrEnd[0] = draw.end.x;
		inst.axisOrEnd[1] = draw.end.y;
		inst.axisOrEnd[2] = draw.end.z;
		inst.axisOrEnd[3] = lm.widthEnd;
		inst.color[0] = std::max( 0.0f, draw.color.r );
		inst.color[1] = std::max( 0.0f, draw.color.g );
		inst.color[2] = std::max( 0.0f, draw.color.b );
		inst.color[3] = a;
		inst.fxParams[0] = static_cast<float>( lm.modeAndFlags );
		inst.fxParams[1] = -1.0f;
		inst.fxParams[2] = stScale;
		inst.fxParams[3] = static_cast<float>( nowUs_ % 3600000000LL ) * 1e-6f;
		if ( !draw.velocityStreak ) {
			inst.fireParams[0] = stScale;
			inst.fireParams[1] = 1.35f; // HDR core boost (keeps stacked dual-layer phasers saturated)
			inst.fireParams[2] = 24.0f; // traveling plasma pulse speed
			inst.fireParams[3] = 0.0f;  // smooth beam (no arc chaos)
		}

		int32_t flags = RFX_FLAG_BLEND_ADDITIVE;
		if ( draw.flags & dffx::prim_flags::kDepthHack ) flags |= RFX_FLAG_DEPTH_HACK;
		if ( draw.portal ) flags |= RFX_FLAG_PORTAL;
		cb_.addFxInstances( sh, &inst, 1, flags );

		if ( lm.emitSlideLight && !draw.portal && cb_.addLight && beamLightsThisFrame_ < df3::cgame::kMaxBeamLightsPerFrame ) {
			const float sPt[3] = { draw.start.x, draw.start.y, draw.start.z };
			const float ePt[3] = { draw.end.x, draw.end.y, draw.end.z };
			const float vOrg[3] = { viewState_.origin.x, viewState_.origin.y, viewState_.origin.z };
			const float rgb[3] = { inst.color[0], inst.color[1], inst.color[2] };
			const auto sl = df3::cgame::ComputeBeamSlideLight( sPt, ePt, vOrg, std::max( lm.widthStart, lm.widthEnd ), rgb, a );
			if ( sl.valid ) {
				++beamLightsThisFrame_;
				cb_.addLight( sl.origin, sl.radius, sl.rgb[0], sl.rgb[1], sl.rgb[2] );
			}
		}
		return;
	}

	// Fallback camera-facing poly quads when addFxInstances is not bound.
	if ( cb_.addPoly ) {
		vec3_t start = { draw.start.x, draw.start.y, draw.start.z };
		vec3_t end = { draw.end.x, draw.end.y, draw.end.z };
		vec3_t delta;
		VectorSubtract( end, start, delta );
		if ( VectorLengthSquared( delta ) < 0.25f ) return;

		vec3_t viewOrg = { viewState_.origin.x, viewState_.origin.y, viewState_.origin.z };
		vec3_t viewUp = { viewState_.axis.axis[2].x, viewState_.axis.axis[2].y, viewState_.axis.axis[2].z };
		vec3_t up;
		df3::cgame::ComputeBeamBillboardUp( start, end, viewOrg, viewUp, up );

		const float w0 = std::clamp( draw.widthStart, 0.5f, 32.0f );
		const float w1 = std::clamp( draw.widthEnd > 0.0f ? draw.widthEnd : draw.widthStart, 0.5f, 32.0f );
		const float mul = ( ( draw.flags & dffx::prim_flags::kUseAlpha ) != 0u ) ? a : 1.0f;
		const byte r = static_cast<byte>( std::clamp( static_cast<int>( draw.color.r * mul * 255.0f ), 0, 255 ) );
		const byte g = static_cast<byte>( std::clamp( static_cast<int>( draw.color.g * mul * 255.0f ), 0, 255 ) );
		const byte b = static_cast<byte>( std::clamp( static_cast<int>( draw.color.b * mul * 255.0f ), 0, 255 ) );
		const byte al = static_cast<byte>( std::clamp( static_cast<int>( a * 255.0f ), 0, 255 ) );
		if ( al <= 1 ) return;

		polyVert_t verts[4];
		VectorMA( start,  w0, up, verts[0].xyz ); verts[0].st[0] = 0.0f; verts[0].st[1] = 0.0f;
		VectorMA( start, -w0, up, verts[1].xyz ); verts[1].st[0] = 0.0f; verts[1].st[1] = 1.0f;
		VectorMA( end,   -w1, up, verts[2].xyz ); verts[2].st[0] = draw.stScale; verts[2].st[1] = 1.0f;
		VectorMA( end,    w1, up, verts[3].xyz ); verts[3].st[0] = draw.stScale; verts[3].st[1] = 0.0f;
		for ( int i = 0; i < 4; ++i ) {
			verts[i].modulate[0] = r;
			verts[i].modulate[1] = g;
			verts[i].modulate[2] = b;
			verts[i].modulate[3] = al;
		}
		cb_.addPoly( sh, 4, verts );
		polyVert_t backVerts[4] = { verts[0], verts[3], verts[2], verts[1] };
		cb_.addPoly( sh, 4, backVerts );
		return;
	}

	if ( cb_.addRefEntity ) {
		refEntity_t re{};
		re.reType = RT_LINE;
		re.customShader = sh;
		draw.start.CopyTo( re.origin );
		draw.end.CopyTo( re.oldorigin );
		re.radius = std::clamp( draw.widthStart, 0.5f, 32.0f );
		re.shaderRGBA[0] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.r * 255.0f ), 0, 255 ) );
		re.shaderRGBA[1] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.g * 255.0f ), 0, 255 ) );
		re.shaderRGBA[2] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.b * 255.0f ), 0, 255 ) );
		re.shaderRGBA[3] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.a * 255.0f ), 0, 255 ) );
		cb_.addRefEntity( &re );
	}
}

void HazardDffxHost::SubmitCylinder( const dffx::CylinderDraw &draw ) {
	const int32_t sh = ( draw.material > 0 ) ? draw.material : whiteShader_;
	if ( sh <= 0 ) return;

	const float a = std::clamp( draw.color.a, 0.0f, 1.0f );
	if ( a <= 0.005f ) return;

	// FX-02: Route cylinder emitters to GPU-instanced RFX_MODE_ENERGY_BEAM SSBO.
	if ( cb_.addFxInstances ) {
		const float len = std::max( 0.5f, draw.length );
		float ax = draw.axis.x, ay = draw.axis.y, az = draw.axis.z;
		const float axLen = std::sqrt( ax * ax + ay * ay + az * az );
		if ( axLen > 1e-4f ) {
			ax /= axLen; ay /= axLen; az /= axLen;
		} else {
			ax = 0.0f; ay = 0.0f; az = 1.0f;
		}
		const float r0 = std::clamp( draw.radiusStart, 0.35f, 64.0f );
		const float r1 = std::clamp( draw.radiusEnd > 0.0f ? draw.radiusEnd : r0, 0.35f, 64.0f );

		refFxInstance_t inst{};
		inst.posRadius[0] = draw.origin.x;
		inst.posRadius[1] = draw.origin.y;
		inst.posRadius[2] = draw.origin.z;
		inst.posRadius[3] = r0;
		inst.axisOrEnd[0] = draw.origin.x + ax * len;
		inst.axisOrEnd[1] = draw.origin.y + ay * len;
		inst.axisOrEnd[2] = draw.origin.z + az * len;
		inst.axisOrEnd[3] = r1;
		inst.color[0] = std::max( 0.0f, draw.color.r );
		inst.color[1] = std::max( 0.0f, draw.color.g );
		inst.color[2] = std::max( 0.0f, draw.color.b );
		inst.color[3] = a;
		inst.fxParams[0] = static_cast<float>( RFX_MODE_ENERGY_BEAM );
		inst.fxParams[1] = -1.0f;
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = static_cast<float>( nowUs_ % 3600000000LL ) * 1e-6f;
		inst.fireParams[0] = 1.0f;
		inst.fireParams[1] = 1.35f;
		inst.fireParams[2] = 24.0f;
		inst.fireParams[3] = 0.0f;

		int32_t flags = RFX_FLAG_BLEND_ADDITIVE;
		if ( draw.flags & dffx::prim_flags::kDepthHack ) flags |= RFX_FLAG_DEPTH_HACK;
		if ( draw.portal ) flags |= RFX_FLAG_PORTAL;
		cb_.addFxInstances( sh, &inst, 1, flags );
		return;
	}

	if ( !cb_.addRefEntity ) return;
	if ( !df3::cgame::AllowFxRefEntity( submittedFxThisFrame_ ) ) return;
	++submittedFxThisFrame_;

	refEntity_t re{};
	re.reType = RT_CYLINDER;
	re.customShader = sh;
	draw.origin.CopyTo( re.origin );
	draw.axis.CopyTo( re.axis[0] );
	re.oldorigin[0] = draw.origin.x + draw.axis.x * draw.length;
	re.oldorigin[1] = draw.origin.y + draw.axis.y * draw.length;
	re.oldorigin[2] = draw.origin.z + draw.axis.z * draw.length;
	re.radius = draw.radiusStart;
	re.rotation = draw.radiusEnd;
	re.shaderRGBA[0] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.r * 255.0f ), 0, 255 ) );
	re.shaderRGBA[1] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.g * 255.0f ), 0, 255 ) );
	re.shaderRGBA[2] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.b * 255.0f ), 0, 255 ) );
	re.shaderRGBA[3] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.a * 255.0f ), 0, 255 ) );
	cb_.addRefEntity( &re );
}

void HazardDffxHost::SubmitElectricity( const dffx::ElectricityDraw &draw ) {
	const int32_t sh = ( draw.material > 0 ) ? draw.material : whiteShader_;
	if ( sh <= 0 ) return;

	if ( cb_.addFxInstances ) {
		const float dx = draw.end.x - draw.start.x;
		const float dy = draw.end.y - draw.start.y;
		const float dz = draw.end.z - draw.start.z;
		if ( dx * dx + dy * dy + dz * dz < 0.25f ) return;

		const float a = std::clamp( draw.color.a, 0.0f, 1.0f );
		if ( a <= 0.005f ) return;
		const float w = std::clamp( draw.width, 0.75f, 32.0f );

		refFxInstance_t inst{};
		inst.posRadius[0] = draw.start.x;
		inst.posRadius[1] = draw.start.y;
		inst.posRadius[2] = draw.start.z;
		inst.posRadius[3] = w;
		inst.axisOrEnd[0] = draw.end.x;
		inst.axisOrEnd[1] = draw.end.y;
		inst.axisOrEnd[2] = draw.end.z;
		inst.axisOrEnd[3] = w;
		inst.color[0] = std::max( 0.0f, draw.color.r );
		inst.color[1] = std::max( 0.0f, draw.color.g );
		inst.color[2] = std::max( 0.0f, draw.color.b );
		inst.color[3] = a;
		inst.fxParams[0] = static_cast<float>( RFX_MODE_ENERGY_BEAM );
		inst.fxParams[1] = -1.0f;
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = static_cast<float>( nowUs_ % 3600000000LL ) * 1e-6f;
		inst.fireParams[0] = 1.0f;
		inst.fireParams[1] = 2.4f;
		inst.fireParams[2] = 32.0f;
		inst.fireParams[3] = std::clamp( draw.chaos > 0.05f ? draw.chaos : 0.65f, 0.2f, 1.8f );

		int32_t flags = RFX_FLAG_BLEND_ADDITIVE;
		if ( draw.flags & dffx::prim_flags::kDepthHack ) flags |= RFX_FLAG_DEPTH_HACK;
		if ( draw.portal ) flags |= RFX_FLAG_PORTAL;
		cb_.addFxInstances( sh, &inst, 1, flags );

		if ( !draw.portal && cb_.addLight && beamLightsThisFrame_ < df3::cgame::kMaxBeamLightsPerFrame ) {
			const float sPt[3] = { draw.start.x, draw.start.y, draw.start.z };
			const float ePt[3] = { draw.end.x, draw.end.y, draw.end.z };
			const float vOrg[3] = { viewState_.origin.x, viewState_.origin.y, viewState_.origin.z };
			const float rgb[3] = { inst.color[0], inst.color[1], inst.color[2] };
			const auto sl = df3::cgame::ComputeBeamSlideLight( sPt, ePt, vOrg, w, rgb, a );
			if ( sl.valid ) {
				++beamLightsThisFrame_;
				cb_.addLight( sl.origin, sl.radius, sl.rgb[0], sl.rgb[1], sl.rgb[2] );
			}
		}
		return;
	}

	if ( !cb_.addRefEntity ) return;
	if ( !df3::cgame::AllowFxRefEntity( submittedFxThisFrame_ ) ) return;
	++submittedFxThisFrame_;

	refEntity_t re{};
	re.reType = RT_ELECTRICITY;
	re.customShader = sh;
	draw.start.CopyTo( re.origin );
	draw.end.CopyTo( re.oldorigin );
	re.radius = std::clamp( draw.width, 0.5f, 32.0f );
	re.shaderRGBA[0] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.r * 255.0f ), 0, 255 ) );
	re.shaderRGBA[1] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.g * 255.0f ), 0, 255 ) );
	re.shaderRGBA[2] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.b * 255.0f ), 0, 255 ) );
	re.shaderRGBA[3] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.a * 255.0f ), 0, 255 ) );
	cb_.addRefEntity( &re );
}

void HazardDffxHost::SubmitRibbonQuad( const dffx::RibbonQuadDraw &draw ) {
	if ( !cb_.addPoly ) return;
	const int32_t sh = ( draw.material > 0 ) ? draw.material : whiteShader_;
	if ( sh <= 0 ) return;

	polyVert_t verts[4];
	for ( int i = 0; i < 4; ++i ) {
		draw.verts[i].CopyTo( verts[i].xyz );
		verts[i].st[0] = draw.uv[i][0];
		verts[i].st[1] = draw.uv[i][1];
		verts[i].modulate[0] = static_cast<byte>( std::clamp( static_cast<int>( draw.colors[i].r * 255.0f ), 0, 255 ) );
		verts[i].modulate[1] = static_cast<byte>( std::clamp( static_cast<int>( draw.colors[i].g * 255.0f ), 0, 255 ) );
		verts[i].modulate[2] = static_cast<byte>( std::clamp( static_cast<int>( draw.colors[i].b * 255.0f ), 0, 255 ) );
		verts[i].modulate[3] = static_cast<byte>( std::clamp( static_cast<int>( draw.colors[i].a * 255.0f ), 0, 255 ) );
	}
	cb_.addPoly( sh, 4, verts );
}

void HazardDffxHost::SubmitModel( const dffx::ModelDraw &draw ) {
	if ( !cb_.addRefEntity || draw.model <= 0 ) return;
	if ( !df3::cgame::AllowFxRefEntity( submittedFxThisFrame_ ) ) return;
	++submittedFxThisFrame_;

	refEntity_t re{};
	re.reType = RT_MODEL;
	re.hModel = draw.model;
	draw.origin.CopyTo( re.origin );
	draw.origin.CopyTo( re.oldorigin );
	draw.axis.CopyTo( re.axis );
	if ( std::fabs( draw.scale - 1.0f ) > 1e-3f ) {
		const float sc = std::clamp( draw.scale, 0.05f, 16.0f );
		VectorScale( re.axis[0], sc, re.axis[0] );
		VectorScale( re.axis[1], sc, re.axis[1] );
		VectorScale( re.axis[2], sc, re.axis[2] );
		re.nonNormalizedAxes = qtrue;
	}
	const float a = std::clamp( draw.color.a, 0.0f, 1.0f );
	if ( a < 0.99f ) {
		re.renderfx |= RF_ALPHA_FADE;
	}
	re.renderfx |= RF_NOSHADOW;
	re.shaderRGBA[0] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.r * a * 255.0f ), 0, 255 ) );
	re.shaderRGBA[1] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.g * a * 255.0f ), 0, 255 ) );
	re.shaderRGBA[2] = static_cast<byte>( std::clamp( static_cast<int>( draw.color.b * a * 255.0f ), 0, 255 ) );
	re.shaderRGBA[3] = static_cast<byte>( std::clamp( static_cast<int>( a * 255.0f ), 0, 255 ) );
	cb_.addRefEntity( &re );
}

void HazardDffxHost::SubmitLight( const dffx::LightDraw &draw ) {
	if ( !cb_.addLight || draw.radius <= 0.5f ) return;
	const float org[3] = { draw.origin.x, draw.origin.y, draw.origin.z };
	cb_.addLight( org, draw.radius, draw.r, draw.g, draw.b );
}

void HazardDffxHost::SubmitDecal( const dffx::DecalDraw &draw ) {
	if ( !cb_.addDecal || draw.material <= 0 ) return;
	refDecal_t dec{};
	dec.hShader = draw.material;
	draw.origin.CopyTo( dec.origin );
	draw.normal.CopyTo( dec.dir );
	dec.orientation = draw.rotationDeg;
	dec.radius = std::max( 1.0f, draw.radius );
	dec.rgba[0] = draw.color.r;
	dec.rgba[1] = draw.color.g;
	dec.rgba[2] = draw.color.b;
	dec.rgba[3] = draw.color.a;
	dec.alphaFade = qtrue;
	dec.spawnTimeMs = static_cast<int>( nowUs_ / 1000LL );
	dec.durationMs = draw.temporary ? 4000 : 10000;
	dec.fadeMs = 1000;
	cb_.addDecal( &dec );
}

void HazardDffxHost::PlaySound( const dffx::Vec3 &origin, int32_t entityId, int32_t channel,
	dffx::SoundHandle sound, bool /*lessAttenuation*/ )
{
	if ( !cb_.startSound || sound <= 0 ) return;
	const float org[3] = { origin.x, origin.y, origin.z };
	cb_.startSound( org, entityId, channel, sound );
}

void HazardDffxHost::PlayLocalSound( dffx::SoundHandle sound, int32_t channel ) {
	if ( !cb_.startLocalSound || sound <= 0 ) return;
	cb_.startLocalSound( sound, channel );
}

void HazardDffxHost::AddLoopingSound( int32_t entityId, const float origin[3], dffx::SoundHandle sound ) {
	if ( !cb_.addLoopingSound || sound <= 0 ) return;
	const float vel[3] = { 0.0f, 0.0f, 0.0f };
	cb_.addLoopingSound( entityId, origin, vel, sound );
}

void HazardDffxHost::CameraShake( const dffx::Vec3 &origin, float intensity, int32_t radius, int64_t durationUs ) {
	if ( cb_.cameraShake ) {
		const float org[3] = { origin.x, origin.y, origin.z };
		cb_.cameraShake( org, intensity, radius, durationUs );
	}
}

// ---------------------------------------------------------------------------
// Native .dffx Runtime State & TIKI Compatibility Fallback

namespace {

struct BeamFx {
	dffx::Vec3 start{};
	dffx::Vec3 end{};
	dffx::MaterialHandle material = 0;
	float width = 2.0f;
	float color[3] = { 1.0f, 0.85f, 0.55f };
	float alpha = 1.0f;
	int numSegments = 1;
	float minOffset = 0.0f;
	float maxOffset = 0.0f;
	bool fade = true;
	int64_t startUs = 0;
	int64_t lifeUs = 120000;
};

struct ComplexParticleFx {
	bool isModel = false;
	bool isOriented = false;
	bool isTail = false;
	bool relative = false;
	int ownerEntNum = -1;
	float localOffset[3] = { 0, 0, 0 };
	dffx::ModelHandle model = 0;
	dffx::MaterialHandle material = 0;
	float origin[3] = { 0, 0, 0 };
	float oldOrigin[3] = { 0, 0, 0 };
	float velocity[3] = { 0, 0, 0 };
	float accel[3] = { 0, 0, 0 };
	float angles[3] = { 0, 0, 0 };
	float avelocity[3] = { 0, 0, 0 };
	float sizeStart = 1.0f;
	float sizeEnd = 1.0f;
	float lengthStart = 12.0f;
	float lengthEnd = 4.0f;
	float drag = 0.0f;
	float bounce = 0.0f;
	bool collision = false;
	float color[3] = { 1, 1, 1 };
	float alphaStart = 1.0f;
	float alphaEnd = 0.0f;
	float emissive = 1.0f;
	float blackbody = 0.0f;
	float innerGlowStart = 0.0f;
	float innerGlowEnd = 0.0f;
	float erosionStart = 0.0f;
	float erosionEnd = 0.0f;
	float distortion = 0.0f;
	float softDistance = 0.0f;
	int64_t startUs = 0;
	int64_t lifeUs = 250000;
};

struct ActiveEmitter {
	std::string name;
	std::string tagName;
	std::string endTagName;
	bool isBeam = false;
	bool enabled = true;
	const dffx::PrimitiveDesc *prim = nullptr; // owned by EffectLibrary deque (pointer-stable)
	dffx::EffectId ownerFxId = 0;
	float spawnAccum = 0.0f;
};

struct EntityFxState {
	int modelIndex = -1;
	int lastAnim = -1;
	int lastFrame = -1;
	int lastTorsoAnim = -1;
	int lastTorsoFrame = -1;
	float animTimeSec = 0.0f;
	float torsoTimeSec = 0.0f;
	int64_t lastSeenFrameUs = 0;
	std::string loopSoundPath;
	dffx::EffectId initFxId = 0;
	std::vector<ActiveEmitter> emitters;
};

struct FxRuntime {
	HazardDffxHost host;
	dffx::EffectLibrary library;
	dffx::ParticlePool pool;
	dffx::BoltCache boltCache;
	dffx::Rng rng{ 0x9E3779B97F4A7C15ull };

	std::vector<BeamFx> beams;
	std::vector<ComplexParticleFx> complexParticles;
	std::unordered_map<int, EntityFxState> entStates;
	df3::cgame::SendOnceGuard sendOnceGuard;
	// Cache (modelIndex, animIndex) -> EffectId (-1 = attempted and missing)
	std::unordered_map<uint64_t, dffx::EffectId> modelAnimFxCache;
	std::unordered_map<int, dffx::EffectId> modelInitFxCache;
	uint64_t frameCounter = 0;
};

FxRuntime gFx;

uint64_t AnimCacheKey( int modelIndex, int animIndex ) {
	return ( static_cast<uint64_t>( static_cast<uint32_t>( modelIndex ) ) << 32 ) |
		   static_cast<uint32_t>( animIndex );
}

std::string SanitizeAnimName( std::string_view raw ) {
	std::string out;
	out.reserve( raw.size() );
	for ( unsigned char c : raw ) {
		if ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ||
			 ( c >= '0' && c <= '9' ) || c == '_' || c == '-' || c == '.' ) {
			out.push_back( static_cast<char>( std::tolower( c ) ) );
		} else {
			out.push_back( '_' );
		}
	}
	return out.empty() ? std::string( "unnamed" ) : out;
}

dffx::ParseCallbacks MakeParseCallbacks() {
	dffx::ParseCallbacks cb;
	cb.registerMaterial = []( std::string_view n ) { return gFx.host.RegisterMaterial( n ); };
	cb.registerModel = []( std::string_view n ) { return gFx.host.RegisterModel( n ); };
	cb.registerSound = []( std::string_view n ) { return gFx.host.RegisterSound( n ); };
	cb.registerEffect = []( std::string_view n ) { return CG_Fx_LoadEffect( n ); };
	return cb;
}

void ResolveTagWorldPose(
	const hz_sv::HazardServer &sv,
	int modelIndex,
	int anim, int frame, int torsoAnim, int torsoFrame,
	const float entOrg[3], const float entAxis[3][3], float entScale,
	std::string_view tagName,
	float outOrg[3], float outDir[3] )
{
	VectorCopy( entOrg, outOrg );
	VectorCopy( entAxis[0], outDir );
	if ( modelIndex <= 0 || tagName.empty() ) return;
	const std::string tagStr( tagName );
	float tagOrg[3], tagAxis[3][3];
	if ( !hz_sv::EvaluateModelTagByName( sv, modelIndex, anim & 0x1FF, frame & 0x1FFF,
			tagStr.c_str(), entScale,
			( torsoAnim & 0x1FF ) > 0, torsoAnim & 0x1FF, torsoFrame & 0x1FFF,
			tagOrg, tagAxis ) ) {
		return;
	}
	TransformByAxis( tagOrg, entOrg, entAxis, 1.0f, outOrg );
	float worldAxis[3][3];
	MulAxis3x3( tagAxis, entAxis, worldAxis );
	VectorCopy( worldAxis[0], outDir );
}

void TraceBeamEndpoint(
	const float start[3], const float dir[3], float maxLen,
	int skipEntNum, float outEnd[3] )
{
	vec3_t ndir = { dir[0], dir[1], dir[2] };
	if ( VectorNormalize( ndir ) < 1e-4f ) {
		ndir[0] = 1.0f; ndir[1] = 0.0f; ndir[2] = 0.0f;
	}
	const dffx::Vec3 s{ start[0], start[1], start[2] };
	const dffx::Vec3 e{ start[0] + ndir[0] * maxLen, start[1] + ndir[1] * maxLen, start[2] + ndir[2] * maxLen };
	dffx::TraceResult tr;
	gFx.host.TraceWorld( s, dffx::Vec3{}, dffx::Vec3{}, e, skipEntNum, true, tr );
	tr.endPos.CopyTo( outEnd );
}

void SpawnBeamFromPrim( const dffx::PrimitiveDesc &p, const float start[3], const float end[3], int64_t nowUs ) {
	if ( gFx.beams.size() >= 512 ) return;
	if ( p.type != dffx::PrimType::Electricity && p.name.find( '|' ) != std::string::npos &&
		 p.chaos > 0.0f && p.chaos < 0.999f && gFx.rng.NextUnit() > p.chaos ) {
		return;
	}
	BeamFx b;
	b.start = dffx::Vec3( start );
	b.end = dffx::Vec3( end );
	b.material = p.materials.Pick( gFx.rng );
	if ( b.material <= 0 ) {
		b.material = gFx.host.RegisterMaterial( "phaserbeam01" );
	}
	b.width = std::clamp( gFx.rng.Sample( p.sizeStart ), 0.35f, 16.0f );
	const dffx::Vec3 col = gFx.rng.Sample( p.rgbStart );
	b.color[0] = col.x; b.color[1] = col.y; b.color[2] = col.z;
	b.alpha = std::clamp( gFx.rng.Sample( p.alphaStart ), 0.0f, 1.0f );
	b.numSegments = std::clamp( static_cast<int>( p.variance.minVal ), 1, 24 );
	b.minOffset = p.density.minVal;
	b.maxOffset = ( p.type == dffx::PrimType::Electricity ) ? p.chaos : 0.0f;
	b.fade = ( ( p.alphaFlags & dffx::curve_flags::kLinear ) != 0u ) || p.lifeUs.maxVal <= 350000;
	b.startUs = nowUs;
	b.lifeUs = std::max<int64_t>( 85000, gFx.rng.Sample( p.lifeUs ) );
	gFx.beams.push_back( b );
	if ( hz_diag::Enabled() ) hz_diag::Get().fxBeamsSpawned++;
}

void SpawnParticleFromPrim(
	const dffx::PrimitiveDesc &p,
	const float org[3],
	const float dir[3],
	int overrideCount,
	int64_t nowUs,
	float fxScale = 1.0f,
	int ownerEntNum = -1 )
{
	const int32_t mat = p.materials.Pick( gFx.rng );
	const int32_t mdl = p.models.Pick( gFx.rng );
	const bool isModel = ( ( p.flags & dffx::prim_flags::kUseModel ) != 0u ) || ( mdl > 0 && mat <= 0 );
	if ( ( isModel && mdl <= 0 ) || ( !isModel && mat <= 0 ) ) {
		return;
	}
	if ( gInVacuum && !isModel && LookupVacuumMatMode( mat ) == 1 ) {
		return; // ZEROG-01: suppress flame/smoke spawn in vacuum
	}
	if ( p.name.find( '|' ) != std::string::npos && p.chaos > 0.0f && p.chaos < 0.999f && gFx.rng.NextUnit() > p.chaos ) {
		return;
	}

	const int count = ( overrideCount > 0 ) ? overrideCount : std::clamp( gFx.rng.Sample( p.spawnCount ), 1, 64 );
	const bool hasSphere = ( p.spawnFlags & dffx::spawn_flags::kOrgOnSphere ) != 0u && p.radius.maxVal > 0.1f;
	const bool hasPhysics = ( p.flags & dffx::prim_flags::kApplyPhysics ) != 0u;
	const bool hasDrag = p.stScale > 1e-4f && p.type == dffx::PrimType::Particle;
	const bool isRelative = ( ( p.flags & dffx::prim_flags::kRelative ) != 0u ) && ownerEntNum >= 0;
	const bool has3DAngles = !isModel &&
		( std::fabs( p.angle.maxVal.x - p.angle.minVal.x ) > 1.0f ||
		  std::fabs( p.angle.maxVal.y - p.angle.minVal.y ) > 1.0f );
	const bool useComplex = isModel || hasPhysics || hasDrag || isRelative || has3DAngles;
	const float childScale = isModel ? gFx.host.GetModelDefScale( mdl ) : 1.0f;
	const float effScale = df3::cgame::ComputeFxScaleFactor( fxScale, 1.0f, childScale );
	// Dense hardlinked additive flares (e.g. compressionspike2 spawnrate 40) stack 20+ cards
	// on one point; attenuate per-card alpha so overlapping additive spikes do not white-out.
	const float alphaScale = ( !isModel && isRelative && p.density.minVal >= 20.0f ) ? 0.35f : 1.0f;

	if ( hz_diag::Enabled() ) {
		if ( isModel ) hz_diag::Get().fxModelParticlesSpawned += count;
		else hz_diag::Get().fxSpritesSpawned += count;
	}

	for ( int c = 0; c < count; ++c ) {
		float spawnOrg[3] = { org[0], org[1], org[2] };
		float spawnOff[3] = { 0, 0, 0 };
		float spawnVel[3] = { 0, 0, 0 };
		const int64_t lifeUs = std::max<int64_t>( 40000, gFx.rng.Sample( p.lifeUs ) );

		if ( hasSphere ) {
			vec3_t sd = { gFx.rng.NextUnit() * 2.0f - 1.0f, gFx.rng.NextUnit() * 2.0f - 1.0f, gFx.rng.NextUnit() * 2.0f - 1.0f };
			if ( VectorNormalize( sd ) < 1e-3f ) { sd[0] = 1.0f; sd[1] = 0.0f; sd[2] = 0.0f; }
			const float rad = gFx.rng.Sample( p.radius ) * effScale;
			const dffx::Vec3 vSample = gFx.rng.Sample( p.velocity );
			const float spd = ( std::fabs( vSample.x ) > 1.0f ) ? std::fabs( vSample.x ) : ( rad / std::max( 0.1f, static_cast<float>( lifeUs ) * 1e-6f ) );
			for ( int a = 0; a < 3; ++a ) {
				spawnOff[a] = sd[a] * rad;
				spawnOrg[a] += spawnOff[a];
				spawnVel[a] = -sd[a] * spd;
			}
		} else {
			const dffx::Vec3 off = gFx.rng.Sample( p.origin1 );
			const dffx::Vec3 vel = gFx.rng.Sample( p.velocity );
			spawnOff[0] = off.x * effScale;
			spawnOff[1] = off.y * effScale;
			spawnOff[2] = off.z * effScale;
			spawnOrg[0] += spawnOff[0]; spawnOrg[1] += spawnOff[1]; spawnOrg[2] += spawnOff[2];
			if ( p.spawnFlags & dffx::spawn_flags::kVelIsAbsolute ) {
				spawnVel[0] = vel.x; spawnVel[1] = vel.y; spawnVel[2] = vel.z;
			} else {
				float basis[3][3];
				BuildBasisFromNormal( dffx::Vec3( dir ), basis );
				for ( int a = 0; a < 3; ++a ) {
					spawnVel[a] = basis[0][a] * vel.x + basis[1][a] * vel.y + basis[2][a] * vel.z;
				}
			}
		}

		const dffx::Vec3 ac = gFx.rng.Sample( p.accel );
		const dffx::Vec3 ang = gFx.rng.Sample( p.angle );
		const dffx::Vec3 avel = gFx.rng.Sample( p.angleDelta );
		const float s0 = std::max( isModel ? 0.04f : 0.75f, gFx.rng.Sample( p.sizeStart ) * effScale );
		const float s1 = std::max( isModel ? 0.04f : 0.5f, gFx.rng.Sample( p.sizeEnd ) * effScale );
		const float a0 = gFx.rng.Sample( p.alphaStart ) * alphaScale;
		const float a1 = gFx.rng.Sample( p.alphaEnd ) * alphaScale;
		const dffx::Vec3 c0 = gFx.rng.Sample( p.rgbStart );
		const dffx::Vec3 c1 = gFx.rng.Sample( p.rgbEnd );

		if ( useComplex ) {
			if ( gFx.complexParticles.size() >= 2048 ) break;
			ComplexParticleFx cp;
			cp.isModel = isModel;
			cp.isOriented = has3DAngles;
			cp.isTail = ( !isModel && p.type == dffx::PrimType::Tail );
			cp.relative = isRelative;
			cp.ownerEntNum = isRelative ? ownerEntNum : -1;
			std::memcpy( cp.localOffset, spawnOff, sizeof( float ) * 3 );
			cp.model = mdl;
			cp.material = mat;
			std::memcpy( cp.origin, spawnOrg, sizeof( float ) * 3 );
			std::memcpy( cp.oldOrigin, spawnOrg, sizeof( float ) * 3 );
			std::memcpy( cp.velocity, spawnVel, sizeof( float ) * 3 );
			cp.accel[0] = ac.x; cp.accel[1] = ac.y; cp.accel[2] = ac.z + gFx.rng.Sample( p.gravity );
			cp.angles[0] = ang.x; cp.angles[1] = ang.y; cp.angles[2] = ang.z;
			cp.avelocity[0] = avel.x; cp.avelocity[1] = avel.y; cp.avelocity[2] = avel.z;
			cp.sizeStart = s0;
			cp.sizeEnd = s1;
			cp.lengthStart = std::max( 1.0f, gFx.rng.Sample( p.lengthStart ) * effScale );
			cp.lengthEnd = std::max( 1.0f, gFx.rng.Sample( p.lengthEnd ) * effScale );
			cp.drag = p.stScale;
			cp.bounce = gFx.rng.Sample( p.bounce );
			cp.collision = hasPhysics;
			cp.color[0] = c0.x; cp.color[1] = c0.y; cp.color[2] = c0.z;
			cp.alphaStart = a0;
			cp.alphaEnd = a1;
			cp.emissive = p.emissive;
			cp.blackbody = p.blackbody;
			cp.innerGlowStart = p.innerGlowStart;
			cp.innerGlowEnd = p.innerGlowEnd;
			cp.erosionStart = p.erosionStart;
			cp.erosionEnd = p.erosionEnd;
			cp.distortion = p.distortion;
			cp.softDistance = p.softDistance;
			cp.startUs = nowUs;
			cp.lifeUs = lifeUs;
			gFx.complexParticles.push_back( cp );
		} else {
			if ( gFx.pool.Count() >= 4096u ) break;
			dffx::ParticleSpawn sp{};
			if ( p.type == dffx::PrimType::OrientedParticle ) {
				sp.type = dffx::PrimType::OrientedParticle;
			} else if ( p.type == dffx::PrimType::Tail ) {
				sp.type = dffx::PrimType::Tail;
			} else {
				sp.type = dffx::PrimType::Particle;
			}
			sp.flags = p.flags;
			sp.material = mat;
			sp.startTimeUs = nowUs;
			sp.lifeUs = lifeUs;
			sp.origin = dffx::Vec3( spawnOrg );
			sp.velocity = dffx::Vec3( spawnVel );
			sp.accel = ac;
			sp.gravity = gFx.rng.Sample( p.gravity );
			sp.elasticity = gFx.rng.Sample( p.bounce );
			sp.endOrNormal = dffx::Vec3( dir );
			sp.rotationDeg = ang.z;
			sp.rotationDeltaDegPerSec = gFx.rng.Sample( p.rotationDelta );
			sp.sizeStart = s0;
			sp.sizeEnd = s1;
			sp.lengthStart = std::max( 1.0f, gFx.rng.Sample( p.lengthStart ) * effScale );
			sp.lengthEnd = std::max( 1.0f, gFx.rng.Sample( p.lengthEnd ) * effScale );
			sp.alphaStart = a0;
			sp.alphaEnd = a1;
			sp.rgbStart = c0;
			sp.rgbEnd = c1;
			sp.flipbookCols = p.flipbookCols;
			sp.flipbookRows = p.flipbookRows;
			sp.flipbookFps = p.flipbookFps;
			sp.erosionStart = p.erosionStart;
			sp.erosionEnd = p.erosionEnd;
			sp.distortion = p.distortion;
			sp.emissive = p.emissive;
			sp.softDistance = p.softDistance;
			sp.blackbody = p.blackbody;
			sp.innerGlowStart = p.innerGlowStart;
			sp.innerGlowEnd = p.innerGlowEnd;
			gFx.pool.Spawn( sp );
		}
	}
}

void SpawnLightFromPrim( const dffx::PrimitiveDesc &p, const float org[3], int64_t nowUs ) {
	dffx::ParticleSpawn sp{};
	sp.type = dffx::PrimType::Light;
	sp.flags = p.flags;
	sp.startTimeUs = nowUs;
	sp.lifeUs = std::max<int64_t>( 40000, gFx.rng.Sample( p.lifeUs ) );
	sp.origin = dffx::Vec3( org );
	sp.sizeStart = gFx.rng.Sample( p.sizeStart );
	sp.sizeEnd = gFx.rng.Sample( p.sizeEnd );
	sp.rgbStart = gFx.rng.Sample( p.rgbStart );
	sp.rgbEnd = gFx.rng.Sample( p.rgbEnd );
	gFx.pool.Spawn( sp );
	if ( hz_diag::Enabled() ) hz_diag::Get().fxLightsSpawned++;
}

void SpawnDecalFromPrim(
	const dffx::PrimitiveDesc &p,
	const float org[3],
	const float dir[3],
	bool alreadyHitSurface,
	const float surfaceNormal[3],
	int skipEntNum )
{
	const int32_t mat = p.materials.Pick( gFx.rng );
	if ( mat <= 0 ) return;

	const float radius = std::max( 4.0f, gFx.rng.Sample( p.sizeStart ) );
	dffx::Vec3 hitOrg( org );
	dffx::Vec3 hitNormal( surfaceNormal );

	if ( !alreadyHitSurface ) {
		bool found = false;
		vec3_t ndir = { dir[0], dir[1], dir[2] };
		const float traceRange = std::max( 96.0f, radius * 2.0f );
		if ( VectorNormalize( ndir ) > 1e-3f ) {
			const dffx::Vec3 s{ org[0], org[1], org[2] };
			const dffx::Vec3 e{ org[0] + ndir[0] * traceRange, org[1] + ndir[1] * traceRange, org[2] + ndir[2] * traceRange };
			dffx::TraceResult tr;
			gFx.host.TraceWorld( s, dffx::Vec3{}, dffx::Vec3{}, e, skipEntNum, true, tr );
			if ( tr.fraction < 1.0f ) {
				hitOrg = tr.endPos;
				hitNormal = tr.planeNormal;
				found = true;
			}
		}
		if ( !found ) {
			const dffx::Vec3 s{ org[0], org[1], org[2] + 8.0f };
			const dffx::Vec3 e{ org[0], org[1], org[2] - traceRange };
			dffx::TraceResult tr;
			gFx.host.TraceWorld( s, dffx::Vec3{}, dffx::Vec3{}, e, skipEntNum, true, tr );
			if ( tr.fraction < 1.0f ) {
				hitOrg = tr.endPos;
				hitNormal = tr.planeNormal;
				found = true;
			}
		}
		if ( !found ) return;
	}

	dffx::DecalDraw dd{};
	dd.origin = hitOrg;
	dd.normal = hitNormal;
	dd.material = mat;
	dd.radius = radius;
	dd.rotationDeg = gFx.rng.NextUnit() * 360.0f;
	const dffx::Vec3 col = gFx.rng.Sample( p.rgbStart );
	const float alpha = std::clamp( gFx.rng.Sample( p.alphaStart ), 0.05f, 1.0f );
	dd.color = { col.x, col.y, col.z, alpha };
	dd.temporary = false;
	gFx.host.SubmitDecal( dd );
}

dffx::EffectId LoadModelInitFx( hz_sv::HazardServer &sv, const std::string &modelName, int modelIndex ) {
	auto it = gFx.modelInitFxCache.find( modelIndex );
	if ( it != gFx.modelInitFxCache.end() ) return it->second;

	const std::string fxName = modelName + "/init";
	dffx::EffectId id = CG_Fx_LoadEffect( fxName );
	if ( id <= 0 ) {
		id = hz_sv::BuildModelInitEffect( sv, modelIndex, gFx.host, gFx.library );
	}
	gFx.modelInitFxCache.emplace( modelIndex, id );
	return id;
}

dffx::EffectId LoadModelAnimFx( hz_sv::HazardServer &sv, const std::string &modelName, int modelIndex, int animIdx ) {
	const uint64_t key = AnimCacheKey( modelIndex, animIdx );
	auto it = gFx.modelAnimFxCache.find( key );
	if ( it != gFx.modelAnimFxCache.end() ) return it->second;

	dffx::EffectId id = 0;
	const int numAnims = hz_sv::ModelNumAnims( sv, modelIndex );
	if ( animIdx >= 0 && animIdx < numAnims ) {
		const std::string animName = SanitizeAnimName( hz_sv::ModelAnimAlias( sv, modelIndex, animIdx ) );
		id = CG_Fx_LoadEffect( modelName + "/" + animName );
		if ( id <= 0 ) {
			id = hz_sv::BuildModelAnimEffect( sv, modelIndex, animIdx, gFx.host, gFx.library );
		}
	}
	gFx.modelAnimFxCache.emplace( key, id );
	return id;
}

void InitEntityStateFromEffect( hz_sv::HazardServer &sv, const std::string &modelName, int modelIndex, EntityFxState &st ) {
	st.emitters.clear();
	st.loopSoundPath.clear();
	st.initFxId = LoadModelInitFx( sv, modelName, modelIndex );
	if ( st.initFxId <= 0 ) return;

	const dffx::EffectDesc *fx = gFx.library.Get( st.initFxId );
	if ( !fx ) return;

	for ( const dffx::PrimitiveDesc &p : fx->primitives ) {
		const auto parts = SplitPipeMeta( p.name );
		if ( parts.size() < 2 ) continue;
		const std::string_view verb = parts[1];
		if ( verb == "tagbeamemitter" || verb == "originbeamemitter" ||
			 verb == "tagemitter" || verb == "originemitter" ) {
			ActiveEmitter em;
			em.tagName = ( parts.size() >= 3 ) ? std::string( parts[2] ) : std::string{};
			em.name = ( parts.size() >= 4 ) ? LowerAscii( parts[3] ) : std::string{};
			em.endTagName = ( parts.size() >= 5 ) ? std::string( parts[4] ) : std::string{};
			em.isBeam = ( verb == "tagbeamemitter" || verb == "originbeamemitter" );
			em.enabled = ( p.name.find( "|startoff" ) == std::string::npos );
			em.prim = &p;
			em.ownerFxId = st.initFxId;
			st.emitters.push_back( std::move( em ) );
			if ( hz_diag::Enabled() ) hz_diag::Get().fxEmittersCreated++;
		}
	}
}

void ExecuteAnimPhase(
	hz_sv::HazardServer &sv,
	int modelIndex,
	float modelScale,
	EntityFxState &st,
	dffx::EffectId fxId,
	std::string_view wantedPhase,
	int entNum,
	bool isViewmodel,
	int anim, int frame, int torsoAnim, int torsoFrame,
	const float entOrg[3], const float entAxis[3][3], float entScale,
	int64_t nowUs )
{
	if ( fxId <= 0 ) return;
	const dffx::EffectDesc *fx = gFx.library.Get( fxId );
	if ( !fx ) return;

	const dffx::ViewState vs = gFx.host.GetViewState();
	const float viewOrg[3] = { vs.origin.x, vs.origin.y, vs.origin.z };
	const float viewFwd[3] = { vs.axis.axis[0].x, vs.axis.axis[0].y, vs.axis.axis[0].z };
	const float viewRight[3] = { vs.axis.axis[1].x, vs.axis.axis[1].y, vs.axis.axis[1].z };
	const float viewUp[3] = { vs.axis.axis[2].x, vs.axis.axis[2].y, vs.axis.axis[2].z };

	for ( const dffx::PrimitiveDesc &p : fx->primitives ) {
		const auto parts = SplitPipeMeta( p.name );
		if ( parts.size() < 2 ) continue;
		if ( parts[0] == "companion_dlight" && p.type == dffx::PrimType::Light ) {
			if ( parts.size() >= 3 && parts[1] == wantedPhase ) {
				float org[3];
				VectorCopy( entOrg, org );
				if ( parts.size() >= 4 && !parts[3].empty() ) {
					float dir[3];
					ResolveTagWorldPose( sv, modelIndex, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, parts[3], org, dir );
				}
				SpawnLightFromPrim( p, org, nowUs );
			}
			continue;
		}
		if ( parts[0] == "companion_decal" && p.type == dffx::PrimType::Decal ) {
			if ( parts.size() >= 3 && parts[1] == wantedPhase ) {
				float org[3], dir[3];
				VectorCopy( entOrg, org );
				VectorCopy( entAxis[0], dir );
				if ( parts.size() >= 4 && !parts[3].empty() ) {
					ResolveTagWorldPose( sv, modelIndex, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, parts[3], org, dir );
				}
				if ( parts[2] == "tagtraceimpactspawn" ) {
					vec3_t traceDir = {
						isViewmodel ? viewFwd[0] : dir[0],
						isViewmodel ? viewFwd[1] : dir[1],
						isViewmodel ? viewFwd[2] : dir[2]
					};
					if ( VectorNormalize( traceDir ) < 1e-4f ) {
						traceDir[0] = 1.0f; traceDir[1] = 0.0f; traceDir[2] = 0.0f;
					}
					const float maxLen = 2048.0f;
					const float *sPt = isViewmodel ? viewOrg : org;
					const dffx::Vec3 s( sPt );
					const dffx::Vec3 e{ sPt[0] + traceDir[0] * maxLen, sPt[1] + traceDir[1] * maxLen, sPt[2] + traceDir[2] * maxLen };
					dffx::TraceResult tr;
					gFx.host.TraceWorld( s, dffx::Vec3{}, dffx::Vec3{}, e, isViewmodel ? 0 : entNum, true, tr );
					if ( tr.fraction < 1.0f ) {
						float hitPt[3], hitN[3];
						tr.endPos.CopyTo( hitPt );
						tr.planeNormal.CopyTo( hitN );
						SpawnDecalFromPrim( p, hitPt, traceDir, true, hitN, isViewmodel ? 0 : entNum );
					}
				} else {
					SpawnDecalFromPrim( p, org, dir, false, dir, isViewmodel ? 0 : entNum );
				}
			}
			continue;
		}
		if ( parts[0] != wantedPhase ) continue;
		const std::string_view verb = parts[1];
		const std::string_view arg = ( parts.size() >= 3 ) ? parts[2] : std::string_view{};

		if ( verb == "sound" || verb == "loopsound" || verb == "footstepsound" ) {
			std::string snd( arg );
			if ( verb == "footstepsound" ) snd = "snd_step_metal";
			if ( snd.find( '/' ) == std::string::npos && snd.find( '\\' ) == std::string::npos ) {
				const char *aliased = hz_sv::ResolveModelSoundAlias( sv, modelIndex, snd.c_str() );
				if ( aliased && *aliased ) snd = aliased;
			}
			if ( verb == "loopsound" ) {
				st.loopSoundPath = snd;
			} else {
				const int32_t sfx = gFx.host.ResolveSoundHandle( snd );
				if ( sfx > 0 ) {
					if ( isViewmodel ) {
						gFx.host.PlayLocalSound( sfx, CHAN_WEAPON );
					} else {
						gFx.host.PlaySound( dffx::Vec3( entOrg ), entNum, CHAN_AUTO, sfx, false );
					}
				}
			}
		} else if ( verb == "stoploopsound" ) {
			st.loopSoundPath.clear();
		} else if ( verb == "emitteron" ) {
			const std::string target = LowerAscii( arg );
			for ( auto &em : st.emitters ) {
				if ( em.name == target ) em.enabled = true;
			}
		} else if ( verb == "emitteroff" ) {
			const std::string target = LowerAscii( arg );
			for ( auto &em : st.emitters ) {
				if ( em.name == target ) em.enabled = false;
			}
		} else if ( verb == "tagbeamspawn" || verb == "originbeamspawn" ) {
			float org[3], dir[3], endPt[3];
			if ( verb == "tagbeamspawn" ) {
				ResolveTagWorldPose( sv, modelIndex, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, arg, org, dir );
			} else {
				VectorCopy( entOrg, org );
				VectorCopy( entAxis[0], dir );
			}
			const float maxLen = ( p.type == dffx::PrimType::Tail && p.lengthStart.maxVal < 64.0f )
				? 2048.0f
				: std::max( 16.0f, p.lengthStart.maxVal );
			if ( isViewmodel ) {
				TraceBeamEndpoint( viewOrg, viewFwd, maxLen, 0, endPt );
			} else {
				TraceBeamEndpoint( org, dir, maxLen, entNum, endPt );
			}
			SpawnBeamFromPrim( p, org, endPt, nowUs );
		} else if ( verb == "tagtraceimpactspawn" ) {
			float org[3], dir[3], hitPt[3], hitN[3] = { 0.0f, 0.0f, 1.0f };
			ResolveTagWorldPose( sv, modelIndex, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, arg, org, dir );
			float traceDir[3] = {
				isViewmodel ? viewFwd[0] : dir[0],
				isViewmodel ? viewFwd[1] : dir[1],
				isViewmodel ? viewFwd[2] : dir[2]
			};
			if ( p.variance.minVal > 0.0f || p.variance.maxVal > 0.0f ) {
				const float sx = ( gFx.rng.NextUnit() * 2.0f - 1.0f ) * ( p.variance.minVal * 0.001f );
				const float sy = ( gFx.rng.NextUnit() * 2.0f - 1.0f ) * ( p.variance.maxVal * 0.001f );
				VectorMA( traceDir, sx, viewRight, traceDir );
				VectorMA( traceDir, sy, viewUp, traceDir );
			}
			if ( VectorNormalize( traceDir ) < 1e-4f ) {
				traceDir[0] = 1.0f; traceDir[1] = 0.0f; traceDir[2] = 0.0f;
			}
			const float maxLen = ( p.type == dffx::PrimType::Tail && p.lengthStart.maxVal < 64.0f )
				? 2048.0f
				: std::max( 16.0f, p.lengthStart.maxVal );
			const float *sPt = isViewmodel ? viewOrg : org;
			const dffx::Vec3 s( sPt );
			const dffx::Vec3 e{ sPt[0] + traceDir[0] * maxLen, sPt[1] + traceDir[1] * maxLen, sPt[2] + traceDir[2] * maxLen };
			dffx::TraceResult tr;
			gFx.host.TraceWorld( s, dffx::Vec3{}, dffx::Vec3{}, e, isViewmodel ? 0 : entNum, true, tr );
			tr.endPos.CopyTo( hitPt );
			tr.planeNormal.CopyTo( hitN );
			if ( p.type == dffx::PrimType::Decal ) {
				if ( tr.fraction < 1.0f ) {
					SpawnDecalFromPrim( p, hitPt, traceDir, true, hitN, isViewmodel ? 0 : entNum );
				}
			} else {
				const float fxScale = df3::cgame::ComputeFxScaleFactor( entScale, modelScale );
				SpawnParticleFromPrim( p, hitPt, traceDir, 0, nowUs, fxScale, entNum );
			}
		} else if ( verb == "tagspawn" || verb == "originspawn" ) {
			float org[3], dir[3];
			if ( verb == "tagspawn" ) {
				ResolveTagWorldPose( sv, modelIndex, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, arg, org, dir );
			} else {
				VectorCopy( entOrg, org );
				VectorCopy( entAxis[0], dir );
			}
			if ( p.type == dffx::PrimType::Decal ) {
				SpawnDecalFromPrim( p, org, dir, false, dir, isViewmodel ? 0 : entNum );
			} else {
				const float fxScale = df3::cgame::ComputeFxScaleFactor( entScale, modelScale );
				SpawnParticleFromPrim( p, org, dir, 0, nowUs, fxScale, entNum );
			}
		} else if ( verb == "tagdlight" || verb == "dlight" ) {
			float org[3], dir[3];
			if ( verb == "tagdlight" ) {
				ResolveTagWorldPose( sv, modelIndex, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, arg, org, dir );
			} else {
				VectorCopy( entOrg, org );
			}
			SpawnLightFromPrim( p, org, nowUs );
		}
	}
}

void DrawSegmentedBeam( const BeamFx &b ) {
	if ( b.material <= 0 || b.alpha <= 0.005f ) return;
	if ( b.numSegments <= 1 || b.maxOffset <= 0.01f ) {
		dffx::LineDraw ld{};
		ld.start = b.start;
		ld.end = b.end;
		ld.widthStart = b.width;
		ld.widthEnd = b.width;
		ld.stScale = 1.0f;
		ld.color = { b.color[0], b.color[1], b.color[2], b.alpha };
		ld.material = b.material;
		ld.flags = dffx::prim_flags::kUseAlpha;
		gFx.host.SubmitLine( ld );
		return;
	}

	const int segs = std::clamp( b.numSegments, 2, 24 );
	dffx::Vec3 prev = b.start;
	const float span = std::max( b.minOffset, b.maxOffset );
	for ( int s = 1; s <= segs; ++s ) {
		const float t = static_cast<float>( s ) / static_cast<float>( segs );
		dffx::Vec3 pt{
			b.start.x + ( b.end.x - b.start.x ) * t,
			b.start.y + ( b.end.y - b.start.y ) * t,
			b.start.z + ( b.end.z - b.start.z ) * t
		};
		if ( s < segs ) {
			const float env = std::sin( t * 3.14159265f );
			pt.x += ( gFx.rng.NextUnit() * 2.0f - 1.0f ) * span * env;
			pt.y += ( gFx.rng.NextUnit() * 2.0f - 1.0f ) * span * env;
			pt.z += ( gFx.rng.NextUnit() * 2.0f - 1.0f ) * span * env;
		}
		dffx::LineDraw ld{};
		ld.start = prev;
		ld.end = pt;
		ld.widthStart = b.width;
		ld.widthEnd = b.width;
		ld.stScale = 1.0f;
		ld.color = { b.color[0], b.color[1], b.color[2], b.alpha };
		ld.material = b.material;
		ld.flags = dffx::prim_flags::kUseAlpha;
		gFx.host.SubmitLine( ld );
		prev = pt;
	}
}

} // namespace

// ---------------------------------------------------------------------------
// Public C++ Entrypoints

void CG_Fx_Init( const FxHostCallbacks &cb, int32_t whiteShaderHandle ) {
	gFx.host.Configure( cb, whiteShaderHandle );
	gFx.host.SetServerContext( hz_sv::ActiveServer(), nullptr );
	gFx.library.Clear();
	gFx.pool.Clear();
	gFx.boltCache.Reset();
	gFx.beams.clear();
	gFx.complexParticles.clear();
	gFx.entStates.clear();
	gFx.sendOnceGuard.Clear();
	gFx.modelAnimFxCache.clear();
	gFx.modelInitFxCache.clear();
	gFx.frameCounter = 0;
}

void CG_Fx_Shutdown() {
	gFx.library.Clear();
	gFx.pool.Clear();
	gFx.boltCache.Reset();
	gFx.beams.clear();
	gFx.complexParticles.clear();
	gFx.entStates.clear();
	gFx.sendOnceGuard.Clear();
	gFx.modelAnimFxCache.clear();
	gFx.modelInitFxCache.clear();
	gFx.host.ClearCaches();
	gFx.host.SetServerContext( nullptr, nullptr );
}

void CG_Fx_Clear() {
	gFx.pool.Clear();
	gFx.boltCache.Reset();
	gFx.beams.clear();
	gFx.complexParticles.clear();
	gFx.entStates.clear();
	gFx.sendOnceGuard.Clear();
}

dffx::EffectId CG_Fx_LoadEffect( std::string_view effectName ) {
	if ( effectName.empty() ) return 0;
	if ( const dffx::EffectId existing = gFx.library.FindByName( effectName ) ) {
		return existing;
	}

	std::string clean = LowerAscii( effectName );
	auto endsWith = [&]( const char *ext ) {
		const size_t n = std::strlen( ext );
		return clean.size() > n && clean.compare( clean.size() - n, n, ext ) == 0;
	};
	if ( endsWith( ".dffx" ) ) clean.resize( clean.size() - 5 );
	if ( endsWith( ".dfscript" ) ) clean.resize( clean.size() - 9 );
	if ( endsWith( ".efx" ) ) clean.resize( clean.size() - 4 );

	const std::string candidates[4] = {
		( clean.rfind( "effect/", 0 ) == 0 ) ? ( clean + ".dffx" ) : ( "effect/" + clean + ".dffx" ),
		"effect/model/" + clean + ".dffx",
		"effect/model/fx/" + clean + ".dffx",
		"effect/" + clean + "/idle.dffx"
	};

	std::string text, chosenPath;
	for ( const std::string &cand : candidates ) {
		if ( gFx.host.ReadTextFile( cand, text ) && !text.empty() ) {
			chosenPath = cand;
			break;
		}
	}
	if ( chosenPath.empty() ) return 0;

	dffx::EffectDesc parsed;
	std::string err;
	if ( !dffx::ParseEffectDfscript( text, chosenPath, MakeParseCallbacks(), parsed, err ) ) {
		return 0;
	}
	dffx::EffectDesc *slot = nullptr;
	const dffx::EffectId id = gFx.library.Allocate( effectName, &slot );
	if ( slot ) {
		*slot = std::move( parsed );
		slot->inUse = true;
		slot->name.assign( effectName.begin(), effectName.end() );
	}
	return id;
}

void CG_Fx_StepEntity(
	hz_sv::HazardServer &sv,
	int stateKey,
	int entNum,
	bool isViewmodel,
	int modelIndex,
	int rawAnim, int frame,
	int rawTorsoAnim, int torsoFrame,
	const float entOrg[3],
	const float entAxis[3][3],
	float entScale,
	const std::vector<hz_sv::EntitySnapshot> *activeEnts,
	const float viewOrg[3],
	const float viewAxis[3][3],
	float dtSec,
	int64_t nowUs,
	bool sendOnce,
	uint32_t spawnGen )
{
	if ( modelIndex <= 0 ) return;
	const char *rawModelName = hz_sv::ModelName( sv, modelIndex );
	if ( !rawModelName || !*rawModelName ) return;
	const std::string modelName( rawModelName );
	const float modelScale = hz_sv::ModelScale( sv, modelIndex );
	const int totalAnims = hz_sv::ModelNumAnims( sv, modelIndex );

	gFx.host.SetServerContext( &sv, activeEnts );
	dffx::ViewState vs{};
	vs.origin = dffx::Vec3( viewOrg );
	vs.axis = dffx::Mat3::FromFloat3x3( viewAxis );
	gFx.host.SetViewState( vs, nowUs );
	gFx.host.RegisterEntityPose( entNum, modelIndex, rawAnim, frame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale );

	// FIX-05: One-shot SVF_SENDONCE entities (explosions, impact bursts) fire entry/frame-0
	// once per (stateKey, spawnGen) and never re-loop or keep persistent emitters alive.
	if ( sendOnce ) {
		if ( dtSec <= 0.0f )
			return;
		if ( !gFx.sendOnceGuard.TryConsume( stateKey, spawnGen ) )
			return;
		const df3::cgame::ExplosionDebrisSpec deb = df3::cgame::ClassifyExplosionDebris( modelName );
		if ( deb.spawn ) {
			const float scaleMul = std::clamp( entScale > 1e-4f ? entScale : 1.0f, 0.5f, 3.0f );
			CG_Debris_SpawnExplosion( entOrg, entAxis[2], deb.radius * scaleMul, deb.intensity,
				deb.metal, deb.hotEmbers, deb.pieceCount );
		}
		EntityFxState tmpSt;
		tmpSt.modelIndex = modelIndex;
		const int curAnim = rawAnim & 0x1FF;
		if ( curAnim >= 0 && curAnim < totalAnims ) {
			sv.EnsureModelAnimLoaded( modelIndex, curAnim );
			const dffx::EffectId curFxId = LoadModelAnimFx( sv, modelName, modelIndex, curAnim );
			ExecuteAnimPhase( sv, modelIndex, modelScale, tmpSt, curFxId, "entry", entNum, isViewmodel,
				curAnim, 0, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, nowUs );
			ExecuteAnimPhase( sv, modelIndex, modelScale, tmpSt, curFxId, "0", entNum, isViewmodel,
				curAnim, 0, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, nowUs );
		}
		gFx.entStates.erase( stateKey );
		return;
	}

	if ( dtSec <= 0.0f ) {
		auto it = gFx.entStates.find( stateKey );
		if ( it == gFx.entStates.end() || it->second.modelIndex != modelIndex )
			return;
		EntityFxState &st = it->second;
		st.lastSeenFrameUs = nowUs;
		const int resolvedFrame = ( st.lastFrame >= 0 ) ? st.lastFrame : 0;
		const int resolvedTorsoFrame = ( st.lastTorsoFrame >= 0 ) ? st.lastTorsoFrame : 0;
		for ( const auto &em : st.emitters ) {
			if ( !em.enabled || !em.prim || !em.isBeam ) continue;
			const dffx::PrimitiveDesc &p = *em.prim;
			float org[3], dir[3], endPt[3];
			ResolveTagWorldPose( sv, modelIndex, rawAnim, resolvedFrame, rawTorsoAnim, resolvedTorsoFrame,
				entOrg, entAxis, entScale, em.tagName, org, dir );
			if ( !em.endTagName.empty() ) {
				float dummyDir[3];
				ResolveTagWorldPose( sv, modelIndex, rawAnim, resolvedFrame, rawTorsoAnim, resolvedTorsoFrame,
					entOrg, entAxis, entScale, em.endTagName, endPt, dummyDir );
			} else if ( isViewmodel ) {
				TraceBeamEndpoint( viewOrg, viewAxis[0], std::max( 16.0f, p.lengthStart.maxVal ), 0, endPt );
			} else {
				TraceBeamEndpoint( org, dir, std::max( 16.0f, p.lengthStart.maxVal ), entNum, endPt );
			}
			BeamFx bf;
			bf.start = dffx::Vec3( org );
			bf.end = dffx::Vec3( endPt );
			bf.material = p.materials.Pick( gFx.rng );
			if ( bf.material <= 0 ) bf.material = gFx.host.RegisterMaterial( "phaserbeam01" );
			bf.width = std::clamp( gFx.rng.Sample( p.sizeStart ), 0.35f, 16.0f );
			const dffx::Vec3 col = gFx.rng.Sample( p.rgbStart );
			bf.color[0] = col.x; bf.color[1] = col.y; bf.color[2] = col.z;
			bf.alpha = std::clamp( gFx.rng.Sample( p.alphaStart ), 0.0f, 1.0f );
			bf.numSegments = std::clamp( static_cast<int>( p.variance.minVal ), 1, 24 );
			bf.minOffset = p.density.minVal;
			bf.maxOffset = p.chaos;
			DrawSegmentedBeam( bf );
		}
		return;
	}

	EntityFxState &st = gFx.entStates[stateKey];
	st.lastSeenFrameUs = nowUs;
	if ( st.modelIndex != modelIndex ) {
		st.modelIndex = modelIndex;
		st.lastAnim = -1;
		st.lastFrame = -1;
		st.lastTorsoAnim = -1;
		st.lastTorsoFrame = -1;
		st.animTimeSec = 0.0f;
		st.torsoTimeSec = 0.0f;
		InitEntityStateFromEffect( sv, modelName, modelIndex, st );
	}

	auto runAnimTrack = [&]( int curRawAnim, int rawFrame, int &prevAnimKey, int &prevFrame, float &animTimeSec ) -> int {
		const int curAnim = curRawAnim & 0x1FF;
		const int curAnimKey = curRawAnim & ( 0x1FF | ( 1 << 9 ) );
		const int prevAnim = prevAnimKey & 0x1FF;
		if ( curAnim < 0 || curAnim >= totalAnims ) return 0;

		sv.EnsureModelAnimLoaded( modelIndex, curAnim );
		const int numFrames = std::max( 1, hz_sv::ModelAnimNumFrames( sv, modelIndex, curAnim ) );
		const float frameTime = std::max( 0.01f, hz_sv::ModelFrameTime( sv, modelIndex, curAnim, 0 ) );
		const bool explicitFrame = ( rawFrame & ( 1 << 13 ) ) != 0;

		if ( curAnimKey != prevAnimKey ) {
			if ( prevAnimKey >= 0 && prevAnim >= 0 && prevAnim < totalAnims ) {
				const dffx::EffectId prevFxId = LoadModelAnimFx( sv, modelName, modelIndex, prevAnim );
				ExecuteAnimPhase( sv, modelIndex, modelScale, st, prevFxId, "exit", entNum, isViewmodel,
					prevAnim, prevFrame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, nowUs );
			}
			animTimeSec = 0.0f;
			const int curFrame = explicitFrame ? std::clamp( rawFrame & 0x1FFF, 0, numFrames - 1 ) : 0;
			const dffx::EffectId curFxId = LoadModelAnimFx( sv, modelName, modelIndex, curAnim );
			ExecuteAnimPhase( sv, modelIndex, modelScale, st, curFxId, "entry", entNum, isViewmodel,
				curAnim, curFrame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, nowUs );
			ExecuteAnimPhase( sv, modelIndex, modelScale, st, curFxId, std::to_string( curFrame ), entNum, isViewmodel,
				curAnim, curFrame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, nowUs );
			ExecuteAnimPhase( sv, modelIndex, modelScale, st, curFxId, "every", entNum, isViewmodel,
				curAnim, curFrame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, nowUs );
			prevAnimKey = curAnimKey;
			prevFrame = curFrame;
			return curFrame;
		}

		int curFrame = 0;
		if ( explicitFrame ) {
			curFrame = std::clamp( rawFrame & 0x1FFF, 0, numFrames - 1 );
		} else {
			animTimeSec += dtSec;
			curFrame = static_cast<int>( animTimeSec / frameTime ) % numFrames;
		}
		const dffx::EffectId curFxId = LoadModelAnimFx( sv, modelName, modelIndex, curAnim );
		if ( curFrame != prevFrame ) {
			const int stepStart = ( curFrame > prevFrame && ( curFrame - prevFrame ) <= 4 ) ? ( prevFrame + 1 ) : curFrame;
			for ( int f = stepStart; f <= curFrame; ++f ) {
				ExecuteAnimPhase( sv, modelIndex, modelScale, st, curFxId, std::to_string( f ), entNum, isViewmodel,
					curAnim, f, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, nowUs );
				// Fire "every" once per animation frame step, never per render frame (REF-01).
				ExecuteAnimPhase( sv, modelIndex, modelScale, st, curFxId, "every", entNum, isViewmodel,
					curAnim, f, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, nowUs );
			}
			prevFrame = curFrame;
		}
		return curFrame;
	};

	const int resolvedFrame = runAnimTrack( rawAnim, frame, st.lastAnim, st.lastFrame, st.animTimeSec );
	const int resolvedTorsoFrame = ( ( rawTorsoAnim & 0x1FF ) > 0 )
		? runAnimTrack( rawTorsoAnim, torsoFrame, st.lastTorsoAnim, st.lastTorsoFrame, st.torsoTimeSec )
		: 0;

	if ( !st.loopSoundPath.empty() ) {
		const int32_t sfx = gFx.host.ResolveSoundHandle( st.loopSoundPath );
		if ( sfx > 0 ) {
			gFx.host.AddLoopingSound( entNum, entOrg, sfx );
		}
	}

	// Step active continuous emitters (beam emitters + particle emitters).
	for ( auto &em : st.emitters ) {
		if ( !em.enabled || !em.prim ) continue;
		const dffx::PrimitiveDesc &p = *em.prim;
		float org[3], dir[3];
		ResolveTagWorldPose( sv, modelIndex, rawAnim, resolvedFrame, rawTorsoAnim, resolvedTorsoFrame,
			entOrg, entAxis, entScale, em.tagName, org, dir );

		if ( em.isBeam ) {
			float endPt[3];
			if ( !em.endTagName.empty() ) {
				float dummyDir[3];
				ResolveTagWorldPose( sv, modelIndex, rawAnim, resolvedFrame, rawTorsoAnim, resolvedTorsoFrame,
					entOrg, entAxis, entScale, em.endTagName, endPt, dummyDir );
			} else if ( isViewmodel ) {
				TraceBeamEndpoint( viewOrg, viewAxis[0], std::max( 16.0f, p.lengthStart.maxVal ), 0, endPt );
			} else {
				TraceBeamEndpoint( org, dir, std::max( 16.0f, p.lengthStart.maxVal ), entNum, endPt );
			}

			BeamFx bf;
			bf.start = dffx::Vec3( org );
			bf.end = dffx::Vec3( endPt );
			bf.material = p.materials.Pick( gFx.rng );
			if ( bf.material <= 0 ) bf.material = gFx.host.RegisterMaterial( "phaserbeam01" );
			bf.width = std::clamp( gFx.rng.Sample( p.sizeStart ), 0.35f, 16.0f );
			const dffx::Vec3 col = gFx.rng.Sample( p.rgbStart );
			bf.color[0] = col.x; bf.color[1] = col.y; bf.color[2] = col.z;
			bf.alpha = std::clamp( gFx.rng.Sample( p.alphaStart ), 0.0f, 1.0f );
			bf.numSegments = std::clamp( static_cast<int>( p.variance.minVal ), 1, 24 );
			bf.minOffset = p.density.minVal;
			bf.maxOffset = p.chaos;
			DrawSegmentedBeam( bf );
		} else if ( dtSec > 0.0f && p.density.minVal > 0.0f ) {
			em.spawnAccum += dtSec * p.density.minVal;
			const int toSpawn = std::min( static_cast<int>( em.spawnAccum ), 6 );
			if ( toSpawn > 0 ) {
				em.spawnAccum -= static_cast<float>( toSpawn );
				const float fxScale = df3::cgame::ComputeFxScaleFactor( entScale, modelScale );
				SpawnParticleFromPrim( p, org, dir, toSpawn, nowUs, fxScale, entNum );
			}
		}
	}
}

void CG_Fx_SpawnEffect(
	dffx::EffectId id,
	const float origin[3],
	const float axis[3][3],
	int /*entNum*/,
	int64_t nowUs )
{
	const dffx::EffectDesc *fx = gFx.library.Get( id );
	if ( !fx ) return;

	const float defaultAxis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	const float ( &ax )[3][3] = axis ? *reinterpret_cast<const float ( * )[3][3]>( axis ) : defaultAxis;

	const df3::cgame::ExplosionDebrisSpec deb = df3::cgame::ClassifyExplosionDebris( fx->name );
	if ( deb.spawn ) {
		CG_Debris_SpawnExplosion( origin, ax[0], deb.radius, deb.intensity,
			deb.metal, deb.hotEmbers, deb.pieceCount );
	}

	for ( const dffx::PrimitiveDesc &p : fx->primitives ) {
		switch ( p.type ) {
		case dffx::PrimType::Particle:
		case dffx::PrimType::OrientedParticle:
		case dffx::PrimType::Tail:
			SpawnParticleFromPrim( p, origin, ax[0], 0, nowUs );
			break;
		case dffx::PrimType::Cylinder: {
			dffx::CylinderDraw cd{};
			cd.origin = dffx::Vec3( origin );
			cd.axis = dffx::Vec3( ax[0] );
			cd.radiusStart = std::max( 0.5f, gFx.rng.Sample( p.sizeStart ) );
			cd.radiusEnd = std::max( 0.5f, gFx.rng.Sample( p.size2Start ) );
			cd.length = std::max( 1.0f, gFx.rng.Sample( p.lengthStart ) );
			const dffx::Vec3 col = gFx.rng.Sample( p.rgbStart );
			cd.color = { col.x, col.y, col.z, std::clamp( gFx.rng.Sample( p.alphaStart ), 0.0f, 1.0f ) };
			cd.material = p.materials.Pick( gFx.rng );
			cd.flags = p.flags;
			gFx.host.SubmitCylinder( cd );
			break;
		}
		case dffx::PrimType::Line:
		case dffx::PrimType::Electricity: {
			float endPt[3];
			TraceBeamEndpoint( origin, ax[0], std::max( 16.0f, p.lengthStart.maxVal ), -1, endPt );
			SpawnBeamFromPrim( p, origin, endPt, nowUs );
			break;
		}
		case dffx::PrimType::Light:
			SpawnLightFromPrim( p, origin, nowUs );
			break;
		case dffx::PrimType::Sound: {
			const dffx::SoundHandle sfx = p.sounds.Pick( gFx.rng );
			if ( sfx > 0 ) gFx.host.PlaySound( dffx::Vec3( origin ), -1, CHAN_AUTO, sfx, false );
			break;
		}
		case dffx::PrimType::Decal: {
			dffx::DecalDraw dec{};
			dec.origin = dffx::Vec3( origin );
			dec.normal = dffx::Vec3( ax[0] );
			dec.radius = std::max( 2.0f, gFx.rng.Sample( p.sizeStart ) );
			dec.material = p.materials.Pick( gFx.rng );
			dec.color = { 1, 1, 1, 1 };
			gFx.host.SubmitDecal( dec );
			break;
		}
		default:
			break;
		}
	}
}

void CG_Fx_RenderAndStep(
	hz_sv::HazardServer *sv,
	const std::vector<hz_sv::EntitySnapshot> *activeEnts,
	const float viewOrg[3],
	const float viewAxis[3][3],
	float fovX,
	float dtSec,
	int64_t nowUs,
	bool portal )
{
	gFx.host.SetServerContext( sv, activeEnts );
	dffx::ViewState vs{};
	vs.origin = dffx::Vec3( viewOrg );
	vs.axis = dffx::Mat3::FromFloat3x3( viewAxis );
	vs.fovX = fovX;
	gFx.host.SetViewState( vs, nowUs );
	gFx.host.BeginFrameSubmitBudget();
	gFx.boltCache.BeginFrame( ++gFx.frameCounter );

	// Prune stale entity client states & tracked poses (tight 250ms pose window so
	// hardlinked/relative particles vanish promptly when a parent entity hides).
	for ( auto it = gFx.entStates.begin(); it != gFx.entStates.end(); ) {
		if ( nowUs - it->second.lastSeenFrameUs > 2000000LL ) {
			it = gFx.entStates.erase( it );
		} else {
			++it;
		}
	}
	gFx.host.PruneEntityPoses( nowUs, 250000LL );

	// 1. Step & emit standard dffx::ParticlePool (billboards, oriented quads, lights, lines, tails).
	const int64_t dtUs = static_cast<int64_t>( std::max( 0.0f, dtSec ) * 1e6f );
	gFx.pool.StepAndEmit( nowUs, dtUs, portal, gFx.host, gFx.boltCache, gFx.rng );

	// 2. Render & expire timed segmented beams.
	for ( size_t i = 0; i < gFx.beams.size(); ) {
		const BeamFx &b = gFx.beams[i];
		const int64_t age = nowUs - b.startUs;
		if ( age < 0 || age >= b.lifeUs ) {
			gFx.beams[i] = gFx.beams.back();
			gFx.beams.pop_back();
			continue;
		}
		const float frac = 1.0f - static_cast<float>( age ) / static_cast<float>( std::max<int64_t>( 1, b.lifeUs ) );
		BeamFx drawBeam = b;
		drawBeam.alpha = b.fade ? ( b.alpha * frac ) : b.alpha;
		DrawSegmentedBeam( drawBeam );
		++i;
	}

	// 3. Step & render model particles and physics-bouncing/dragged particles (with Jolt raycast bounce).
	for ( size_t i = 0; i < gFx.complexParticles.size(); ) {
		ComplexParticleFx &cp = gFx.complexParticles[i];
		const int64_t age = nowUs - cp.startUs;
		if ( age < 0 || age >= cp.lifeUs ) {
			gFx.complexParticles[i] = gFx.complexParticles.back();
			gFx.complexParticles.pop_back();
			continue;
		}
		if ( cp.relative && cp.ownerEntNum >= 0 ) {
			dffx::Vec3 ownerOrg{};
			if ( !gFx.host.GetEntityOrigin( cp.ownerEntNum, ownerOrg ) ) {
				// Parent hid or was removed: kill hardlinked particle immediately.
				gFx.complexParticles[i] = gFx.complexParticles.back();
				gFx.complexParticles.pop_back();
				continue;
			}
			cp.origin[0] = ownerOrg.x + cp.localOffset[0];
			cp.origin[1] = ownerOrg.y + cp.localOffset[1];
			cp.origin[2] = ownerOrg.z + cp.localOffset[2];
			if ( dtSec > 0.0f ) {
				for ( int a = 0; a < 3; ++a )
					cp.angles[a] += cp.avelocity[a] * dtSec;
			}
		} else if ( dtSec > 0.0f ) {
			std::memcpy( cp.oldOrigin, cp.origin, sizeof( float ) * 3 );
			const float damp = ( cp.drag > 0.0f ) ? std::exp( -cp.drag * dtSec ) : 1.0f;
			float nextOrg[3];
			for ( int a = 0; a < 3; ++a ) {
				cp.velocity[a] = ( cp.velocity[a] + cp.accel[a] * dtSec ) * damp;
				nextOrg[a] = cp.origin[a] + cp.velocity[a] * dtSec;
				cp.angles[a] += cp.avelocity[a] * dtSec;
			}
			if ( cp.collision ) {
				dffx::TraceResult tr;
				gFx.host.TraceWorld( dffx::Vec3( cp.origin ), dffx::Vec3{}, dffx::Vec3{},
					dffx::Vec3( nextOrg ), -1, false, tr );
				if ( tr.fraction < 1.0f ) {
					tr.endPos.CopyTo( nextOrg );
					nextOrg[0] += tr.planeNormal.x * 0.5f;
					nextOrg[1] += tr.planeNormal.y * 0.5f;
					nextOrg[2] += tr.planeNormal.z * 0.5f;
					const float vn = cp.velocity[0] * tr.planeNormal.x +
									 cp.velocity[1] * tr.planeNormal.y +
									 cp.velocity[2] * tr.planeNormal.z;
					if ( vn < 0.0f ) {
						const float k = 1.0f + cp.bounce;
						cp.velocity[0] -= k * vn * tr.planeNormal.x;
						cp.velocity[1] -= k * vn * tr.planeNormal.y;
						cp.velocity[2] -= k * vn * tr.planeNormal.z;
					}
				}
			}
			std::memcpy( cp.origin, nextOrg, sizeof( float ) * 3 );
		}

		const float t = static_cast<float>( age ) / static_cast<float>( std::max<int64_t>( 1, cp.lifeUs ) );
		const float alpha = cp.alphaStart + ( cp.alphaEnd - cp.alphaStart ) * t;
		const float curSize = std::max( 0.05f, cp.sizeStart + ( cp.sizeEnd - cp.sizeStart ) * t );
		const float em = std::max( 0.0f, cp.emissive );

		if ( cp.isModel ) {
			float mAxis[3][3];
			AnglesToAxis( cp.angles, mAxis );
			dffx::ModelDraw md{};
			md.origin = dffx::Vec3( cp.origin );
			md.axis = dffx::Mat3::FromFloat3x3( mAxis );
			md.scale = curSize;
			md.color = { cp.color[0], cp.color[1], cp.color[2], alpha };
			md.model = cp.model;
			gFx.host.SubmitModel( md );
		} else if ( cp.isTail ) {
			float dx = cp.oldOrigin[0] - cp.origin[0];
			float dy = cp.oldOrigin[1] - cp.origin[1];
			float dz = cp.oldOrigin[2] - cp.origin[2];
			float dLen = std::sqrt( dx * dx + dy * dy + dz * dz );
			if ( dLen <= 1e-5f ) {
				dx = -cp.velocity[0]; dy = -cp.velocity[1]; dz = -cp.velocity[2];
				dLen = std::sqrt( dx * dx + dy * dy + dz * dz );
			}
			if ( dLen > 1e-5f ) {
				dx /= dLen; dy /= dLen; dz /= dLen;
			}
			const float curLen = std::max( 1.0f, cp.lengthStart + ( cp.lengthEnd - cp.lengthStart ) * t );
			dffx::LineDraw ld{};
			ld.start = dffx::Vec3( cp.origin );
			ld.end = { cp.origin[0] + dx * curLen, cp.origin[1] + dy * curLen, cp.origin[2] + dz * curLen };
			ld.widthStart = curSize;
			ld.widthEnd = std::max( 0.15f, curSize * 0.25f );
			ld.color = { cp.color[0] * em, cp.color[1] * em, cp.color[2] * em, alpha };
			ld.material = cp.material;
			ld.flags = dffx::prim_flags::kUseAlpha;
			ld.velocityStreak = true;
			gFx.host.SubmitLine( ld );
		} else if ( cp.isOriented ) {
			float qAxis[3][3];
			AnglesToAxis( cp.angles, qAxis );
			dffx::OrientedQuadDraw oq{};
			oq.origin = dffx::Vec3( cp.origin );
			oq.normal = dffx::Vec3( qAxis[0] );
			oq.radius = curSize;
			oq.rotationDeg = cp.angles[2];
			oq.color = { cp.color[0] * em, cp.color[1] * em, cp.color[2] * em, alpha };
			oq.material = cp.material;
			oq.flags = dffx::prim_flags::kUseAlpha;
			gFx.host.SubmitOrientedQuad( oq );
		} else {
			dffx::BillboardDraw bd{};
			bd.origin = dffx::Vec3( cp.origin );
			bd.radius = curSize;
			bd.rotationDeg = cp.angles[2];
			bd.color = { cp.color[0] * em, cp.color[1] * em, cp.color[2] * em, alpha };
			bd.material = cp.material;
			bd.flags = dffx::prim_flags::kUseAlpha;
			bd.erosion = cp.erosionStart + ( cp.erosionEnd - cp.erosionStart ) * t;
			bd.distortion = cp.distortion;
			bd.softDistance = cp.softDistance;
			bd.blackbody = cp.blackbody;
			bd.innerGlow = cp.innerGlowStart + ( cp.innerGlowEnd - cp.innerGlowStart ) * t;
			gFx.host.SubmitBillboard( bd );
		}
		++i;
	}
}

uint32_t CG_Fx_ActiveCount() {
	return gFx.pool.Count() +
		   static_cast<uint32_t>( gFx.beams.size() ) +
		   static_cast<uint32_t>( gFx.complexParticles.size() );
}

bool CG_Fx_GetEntityAnimFrames( int stateKey, int modelIndex, int &outLegsFrame, int &outTorsoFrame ) {
	auto it = gFx.entStates.find( stateKey );
	if ( it == gFx.entStates.end() || it->second.modelIndex != modelIndex ) {
		return false;
	}
	if ( it->second.lastFrame >= 0 ) outLegsFrame = it->second.lastFrame;
	if ( it->second.lastTorsoFrame >= 0 ) outTorsoFrame = it->second.lastTorsoFrame;
	return true;
}

} // namespace cg_fx
