/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dffx/dffx_pool.h"
#include "dffx/dffx_curve.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dffx {

ParticlePool::ParticlePool( uint32_t initialCapacity, uint32_t maxCapacity )
	: maxCapacity_( std::max( maxCapacity, initialCapacity ) )
{
	ResizeStorage( std::max( initialCapacity, 64u ) );
}

void ParticlePool::Clear() noexcept {
	count_ = 0;
	evictCursor_ = 0;
}

void ParticlePool::Reserve( uint32_t capacity ) {
	if ( capacity > capacity_ ) {
		ResizeStorage( std::min( capacity, maxCapacity_ ) );
	}
}

void ParticlePool::ResizeStorage( uint32_t newCap ) {
	capacity_ = newCap;
	primType_.resize( newCap );
	flags_.resize( newCap );
	fxId_.resize( newCap );
	portal_.resize( newCap );
	material_.resize( newCap );
	startUs_.resize( newCap );
	endUs_.resize( newCap );

	posX_.resize( newCap ); posY_.resize( newCap ); posZ_.resize( newCap );
	oldX_.resize( newCap ); oldY_.resize( newCap ); oldZ_.resize( newCap );
	velX_.resize( newCap ); velY_.resize( newCap ); velZ_.resize( newCap );
	accX_.resize( newCap ); accY_.resize( newCap ); accZ_.resize( newCap );
	endX_.resize( newCap ); endY_.resize( newCap ); endZ_.resize( newCap );
	gravity_.resize( newCap ); elasticity_.resize( newCap );
	rot_.resize( newCap ); rotDelta_.resize( newCap ); stScale_.resize( newCap );

	sizeStart_.resize( newCap ); sizeEnd_.resize( newCap ); sizeParm_.resize( newCap );
	size2Start_.resize( newCap ); size2End_.resize( newCap ); size2Parm_.resize( newCap );
	lenStart_.resize( newCap ); lenEnd_.resize( newCap ); lenParm_.resize( newCap );
	alphaStart_.resize( newCap ); alphaEnd_.resize( newCap ); alphaParm_.resize( newCap );
	rgbStartR_.resize( newCap ); rgbStartG_.resize( newCap ); rgbStartB_.resize( newCap );
	rgbEndR_.resize( newCap ); rgbEndG_.resize( newCap ); rgbEndB_.resize( newCap );
	rgbParm_.resize( newCap );

	entityId_.resize( newCap ); modelSlot_.resize( newCap ); socketId_.resize( newCap );
	deathFxId_.resize( newCap ); impactFxId_.resize( newCap );

	fbCols_.resize( newCap ); fbRows_.resize( newCap );
	fbFps_.resize( newCap ); erosionStart_.resize( newCap ); erosionEnd_.resize( newCap );
	distortion_.resize( newCap ); emissive_.resize( newCap ); softDist_.resize( newCap );
	blackbody_.resize( newCap ); innerGlowStart_.resize( newCap ); innerGlowEnd_.resize( newCap );
}

uint32_t ParticlePool::Spawn( const ParticleSpawn &desc ) {
	uint32_t i = 0;
	if ( count_ >= capacity_ ) {
		if ( capacity_ < maxCapacity_ ) {
			const uint32_t nextCap = std::min( maxCapacity_, capacity_ * 2u );
			ResizeStorage( nextCap );
			i = count_++;
		} else {
			// Pool saturated at maxCapacity_: overwrite in-place via FIFO ring
			// cursor so repeated spawns cycle oldest slots instead of thrashing slot 0.
			if ( evictCursor_ >= count_ ) {
				evictCursor_ = 0;
			}
			i = evictCursor_;
			evictCursor_ = ( evictCursor_ + 1u < count_ ) ? ( evictCursor_ + 1u ) : 0u;
		}
	} else {
		i = count_++;
	}
	if ( count_ > highWatermark_ ) {
		highWatermark_ = count_;
	}

	primType_[i] = desc.type;
	flags_[i] = desc.flags;
	fxId_[i] = desc.fxId;
	portal_[i] = desc.portal ? 1u : 0u;
	material_[i] = desc.material;
	startUs_[i] = desc.startTimeUs;
	endUs_[i] = desc.startTimeUs + std::max<int64_t>( desc.lifeUs, 1000 );

	posX_[i] = desc.origin.x; posY_[i] = desc.origin.y; posZ_[i] = desc.origin.z;
	oldX_[i] = desc.origin.x; oldY_[i] = desc.origin.y; oldZ_[i] = desc.origin.z;
	velX_[i] = desc.velocity.x; velY_[i] = desc.velocity.y; velZ_[i] = desc.velocity.z;
	accX_[i] = desc.accel.x; accY_[i] = desc.accel.y; accZ_[i] = desc.accel.z;
	endX_[i] = desc.endOrNormal.x; endY_[i] = desc.endOrNormal.y; endZ_[i] = desc.endOrNormal.z;
	gravity_[i] = desc.gravity;
	elasticity_[i] = desc.elasticity;
	rot_[i] = desc.rotationDeg;
	rotDelta_[i] = desc.rotationDeltaDegPerSec;
	stScale_[i] = desc.stScale;

	sizeStart_[i] = desc.sizeStart; sizeEnd_[i] = desc.sizeEnd; sizeParm_[i] = desc.sizeParm;
	size2Start_[i] = desc.size2Start; size2End_[i] = desc.size2End; size2Parm_[i] = desc.size2Parm;
	lenStart_[i] = desc.lengthStart; lenEnd_[i] = desc.lengthEnd; lenParm_[i] = desc.lengthParm;
	alphaStart_[i] = desc.alphaStart; alphaEnd_[i] = desc.alphaEnd; alphaParm_[i] = desc.alphaParm;
	rgbStartR_[i] = desc.rgbStart.x; rgbStartG_[i] = desc.rgbStart.y; rgbStartB_[i] = desc.rgbStart.z;
	rgbEndR_[i] = desc.rgbEnd.x; rgbEndG_[i] = desc.rgbEnd.y; rgbEndB_[i] = desc.rgbEnd.z;
	rgbParm_[i] = desc.rgbParm;

	entityId_[i] = desc.entityId;
	modelSlot_[i] = desc.modelSlot;
	socketId_[i] = desc.socketId;
	deathFxId_[i] = desc.deathFxId;
	impactFxId_[i] = desc.impactFxId;

	fbCols_[i] = desc.flipbookCols ? desc.flipbookCols : 1u;
	fbRows_[i] = desc.flipbookRows ? desc.flipbookRows : 1u;
	fbFps_[i] = desc.flipbookFps;
	erosionStart_[i] = desc.erosionStart;
	erosionEnd_[i] = desc.erosionEnd;
	distortion_[i] = desc.distortion;
	emissive_[i] = desc.emissive;
	softDist_[i] = desc.softDistance;
	blackbody_[i] = desc.blackbody;
	innerGlowStart_[i] = desc.innerGlowStart;
	innerGlowEnd_[i] = desc.innerGlowEnd;
	return i;
}

void ParticlePool::SwapRemove( uint32_t idx ) noexcept {
	if ( count_ == 0 || idx >= count_ ) {
		return;
	}
	const uint32_t last = --count_;
	if ( idx == last ) {
		return;
	}

	primType_[idx] = primType_[last];
	flags_[idx] = flags_[last];
	fxId_[idx] = fxId_[last];
	portal_[idx] = portal_[last];
	material_[idx] = material_[last];
	startUs_[idx] = startUs_[last];
	endUs_[idx] = endUs_[last];

	posX_[idx] = posX_[last]; posY_[idx] = posY_[last]; posZ_[idx] = posZ_[last];
	oldX_[idx] = oldX_[last]; oldY_[idx] = oldY_[last]; oldZ_[idx] = oldZ_[last];
	velX_[idx] = velX_[last]; velY_[idx] = velY_[last]; velZ_[idx] = velZ_[last];
	accX_[idx] = accX_[last]; accY_[idx] = accY_[last]; accZ_[idx] = accZ_[last];
	endX_[idx] = endX_[last]; endY_[idx] = endY_[last]; endZ_[idx] = endZ_[last];
	gravity_[idx] = gravity_[last]; elasticity_[idx] = elasticity_[last];
	rot_[idx] = rot_[last]; rotDelta_[idx] = rotDelta_[last]; stScale_[idx] = stScale_[last];

	sizeStart_[idx] = sizeStart_[last]; sizeEnd_[idx] = sizeEnd_[last]; sizeParm_[idx] = sizeParm_[last];
	size2Start_[idx] = size2Start_[last]; size2End_[idx] = size2End_[last]; size2Parm_[idx] = size2Parm_[last];
	lenStart_[idx] = lenStart_[last]; lenEnd_[idx] = lenEnd_[last]; lenParm_[idx] = lenParm_[last];
	alphaStart_[idx] = alphaStart_[last]; alphaEnd_[idx] = alphaEnd_[last]; alphaParm_[idx] = alphaParm_[last];
	rgbStartR_[idx] = rgbStartR_[last]; rgbStartG_[idx] = rgbStartG_[last]; rgbStartB_[idx] = rgbStartB_[last];
	rgbEndR_[idx] = rgbEndR_[last]; rgbEndG_[idx] = rgbEndG_[last]; rgbEndB_[idx] = rgbEndB_[last];
	rgbParm_[idx] = rgbParm_[last];

	entityId_[idx] = entityId_[last]; modelSlot_[idx] = modelSlot_[last]; socketId_[idx] = socketId_[last];
	deathFxId_[idx] = deathFxId_[last]; impactFxId_[idx] = impactFxId_[last];

	fbCols_[idx] = fbCols_[last]; fbRows_[idx] = fbRows_[last];
	fbFps_[idx] = fbFps_[last]; erosionStart_[idx] = erosionStart_[last]; erosionEnd_[idx] = erosionEnd_[last];
	distortion_[idx] = distortion_[last]; emissive_[idx] = emissive_[last]; softDist_[idx] = softDist_[last];
	blackbody_[idx] = blackbody_[last];
	innerGlowStart_[idx] = innerGlowStart_[last];
	innerGlowEnd_[idx] = innerGlowEnd_[last];
}

uint32_t ParticlePool::StepAndEmit(
	int64_t nowUs,
	int64_t dtUs,
	bool portal,
	IHost &host,
	BoltCache &boltCache,
	Rng &rng )
{
	const float dtSec = ( dtUs > 0 ) ? static_cast<float>( static_cast<double>( dtUs ) * 1e-6 ) : 0.0f;
	const uint8_t wantPortal = portal ? 1u : 0u;
	uint32_t submitted = 0;

	uint32_t i = 0;
	while ( i < count_ ) {
		if ( portal_[i] != wantPortal ) {
			++i;
			continue;
		}
		if ( nowUs > endUs_[i] || startUs_[i] > nowUs ) {
			SwapRemove( i );
			continue;
		}

		const uint32_t fl = flags_[i];
		const int64_t sUs = startUs_[i];
		const int64_t eUs = endUs_[i];
		const float lifeT = ( eUs > sUs )
			? std::clamp( static_cast<float>( static_cast<double>( nowUs - sUs ) / static_cast<double>( eUs - sUs ) ), 0.0f, 1.0f )
			: 1.0f;

		// Socket attachment via per-frame BoltCache (GPU-03) or kinematic step.
		if ( ( fl & prim_flags::kRelative ) != 0u && entityId_[i] >= 0 && socketId_[i] >= 0 ) {
			Vec3 bOrg{};
			Mat3 bAxis{};
			if ( !boltCache.Resolve( host, entityId_[i], modelSlot_[i], socketId_[i], bOrg, bAxis ) ) {
				SwapRemove( i );
				continue;
			}
			oldX_[i] = posX_[i]; oldY_[i] = posY_[i]; oldZ_[i] = posZ_[i];
			posX_[i] = bOrg.x;   posY_[i] = bOrg.y;   posZ_[i] = bOrg.z;
		} else if ( dtSec > 0.0f ) {
			oldX_[i] = posX_[i]; oldY_[i] = posY_[i]; oldZ_[i] = posZ_[i];
			velX_[i] += accX_[i] * dtSec;
			velY_[i] += accY_[i] * dtSec;
			velZ_[i] += ( accZ_[i] + gravity_[i] ) * dtSec;
			posX_[i] += velX_[i] * dtSec;
			posY_[i] += velY_[i] * dtSec;
			posZ_[i] += velZ_[i] * dtSec;
		}

		rot_[i] += rotDelta_[i] * dtSec;

		// Unified inline curve evaluation (FX-16) for size, rgb, alpha.
		const float wSize  = EvalCurve( nowUs, sUs, eUs, sizeParm_[i], ( fl >> prim_flags::kSizeShift ) & curve_flags::kMask, rng );
		const float wRgb   = EvalCurve( nowUs, sUs, eUs, rgbParm_[i], ( fl >> prim_flags::kRgbShift ) & curve_flags::kMask, rng );
		const float wAlpha = EvalCurve( nowUs, sUs, eUs, alphaParm_[i], ( fl >> prim_flags::kAlphaShift ) & curve_flags::kMask, rng, false );

		const float size = LerpCurve( sizeStart_[i], sizeEnd_[i], wSize );
		float alpha = std::clamp( LerpCurve( alphaStart_[i], alphaEnd_[i], wAlpha ), 0.0f, 1.0f );
		if ( ( ( fl >> prim_flags::kAlphaShift ) & curve_flags::kRand ) != 0u ) {
			alpha *= rng.NextUnit();
		}

		const float emissiveScale = std::max( emissive_[i], 0.0f );
		float r = LerpCurve( rgbStartR_[i], rgbEndR_[i], wRgb ) * emissiveScale;
		float g = LerpCurve( rgbStartG_[i], rgbEndG_[i], wRgb ) * emissiveScale;
		float b = LerpCurve( rgbStartB_[i], rgbEndB_[i], wRgb ) * emissiveScale;
		if ( ( fl & prim_flags::kUseAlpha ) == 0u ) {
			r *= alpha; g *= alpha; b *= alpha;
		}

		const Color4f col{ r, g, b, ( fl & prim_flags::kUseAlpha ) ? alpha : 1.0f };
		const Vec3 pos{ posX_[i], posY_[i], posZ_[i] };

		switch ( primType_[i] ) {
		case PrimType::Particle: {
			BillboardDraw d{};
			d.origin = pos;
			d.radius = size;
			d.rotationDeg = rot_[i];
			d.color = col;
			d.material = material_[i];
			d.flags = fl;
			d.flipbookCols = fbCols_[i];
			d.flipbookRows = fbRows_[i];
			const uint32_t totalFrames = static_cast<uint32_t>( fbCols_[i] ) * static_cast<uint32_t>( fbRows_[i] );
			if ( totalFrames > 1u ) {
				const float elapsedSec = static_cast<float>( static_cast<double>( nowUs - sUs ) * 1e-6 );
				d.flipbookFrame = ( fbFps_[i] > 0.0f )
					? std::fmod( elapsedSec * fbFps_[i], static_cast<float>( totalFrames ) )
					: ( lifeT * static_cast<float>( totalFrames - 1u ) );
			}
			d.erosion = erosionStart_[i] + ( erosionEnd_[i] - erosionStart_[i] ) * lifeT;
			d.distortion = distortion_[i];
			d.softDistance = softDist_[i];
			d.blackbody = blackbody_[i];
			d.innerGlow = innerGlowStart_[i] + ( innerGlowEnd_[i] - innerGlowStart_[i] ) * lifeT;
			d.portal = portal;
			host.SubmitBillboard( d );
			++submitted;
			break;
		}
		case PrimType::OrientedParticle: {
			OrientedQuadDraw d{};
			d.origin = pos;
			d.normal = { endX_[i], endY_[i], endZ_[i] };
			d.radius = size;
			d.rotationDeg = rot_[i];
			d.color = col;
			d.material = material_[i];
			d.flags = fl;
			d.portal = portal;
			host.SubmitOrientedQuad( d );
			++submitted;
			break;
		}
		case PrimType::Line: {
			LineDraw d{};
			d.start = pos;
			d.end = { endX_[i], endY_[i], endZ_[i] };
			d.widthStart = size;
			d.widthEnd = size;
			d.stScale = stScale_[i];
			d.color = col;
			d.material = material_[i];
			d.flags = fl;
			d.portal = portal;
			host.SubmitLine( d );
			++submitted;
			break;
		}
		case PrimType::Tail: {
			const float wLen = EvalCurve( nowUs, sUs, eUs, lenParm_[i], ( fl >> prim_flags::kLengthShift ) & curve_flags::kMask, rng );
			const float length = LerpCurve( lenStart_[i], lenEnd_[i], wLen );
			float dx = oldX_[i] - posX_[i];
			float dy = oldY_[i] - posY_[i];
			float dz = oldZ_[i] - posZ_[i];
			float dLen = std::sqrt( dx * dx + dy * dy + dz * dz );
			if ( dLen <= 1e-5f ) {
				// Frame 0 right after Spawn(): orient tail opposite initial velocity.
				dx = -velX_[i]; dy = -velY_[i]; dz = -velZ_[i];
				dLen = std::sqrt( dx * dx + dy * dy + dz * dz );
			}
			if ( dLen > 1e-5f ) {
				dx /= dLen; dy /= dLen; dz /= dLen;
			}
			LineDraw d{};
			d.start = pos;
			d.end = { posX_[i] + dx * length, posY_[i] + dy * length, posZ_[i] + dz * length };
			d.widthStart = size;
			d.widthEnd = std::max( 0.15f, size * 0.25f );
			d.stScale = stScale_[i];
			d.color = col;
			d.material = material_[i];
			d.flags = fl;
			d.velocityStreak = true;
			d.portal = portal;
			host.SubmitLine( d );
			++submitted;
			break;
		}
		case PrimType::Cylinder: {
			const float wSize2 = EvalCurve( nowUs, sUs, eUs, size2Parm_[i], ( fl >> prim_flags::kSize2Shift ) & curve_flags::kMask, rng );
			const float wLen   = EvalCurve( nowUs, sUs, eUs, lenParm_[i], ( fl >> prim_flags::kLengthShift ) & curve_flags::kMask, rng );
			CylinderDraw d{};
			d.origin = pos;
			d.axis = { endX_[i], endY_[i], endZ_[i] };
			d.radiusStart = size;
			d.radiusEnd = LerpCurve( size2Start_[i], size2End_[i], wSize2 );
			d.length = LerpCurve( lenStart_[i], lenEnd_[i], wLen );
			d.color = col;
			d.material = material_[i];
			d.flags = fl;
			d.portal = portal;
			host.SubmitCylinder( d );
			++submitted;
			break;
		}
		case PrimType::Light: {
			LightDraw d{};
			d.origin = pos;
			d.radius = size;
			d.r = r; d.g = g; d.b = b;
			host.SubmitLight( d );
			++submitted;
			break;
		}
		default:
			break;
		}

		++i;
	}

	return submitted;
}

int ParticlePool::Census( int *counts, int maxId ) const noexcept {
	if ( counts && maxId > 0 ) {
		std::memset( counts, 0, static_cast<size_t>( maxId ) * sizeof( int ) );
	}
	int total = 0;
	for ( uint32_t i = 0; i < count_; ++i ) {
		++total;
		if ( counts && maxId > 0 ) {
			const int id = ( fxId_[i] >= 0 && fxId_[i] < maxId ) ? fxId_[i] : 0;
			counts[id]++;
		}
	}
	return total;
}

} // namespace dffx
