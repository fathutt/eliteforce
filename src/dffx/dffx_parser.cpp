/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dffx/dffx_parser.h"
#include "dffx/dffx_profile.h"
#include "core/dfscript.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <limits>

namespace dffx {

namespace {

std::string ToLower( std::string_view s ) {
	std::string out;
	out.reserve( s.size() );
	for ( char ch : s ) {
		out.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) ) );
	}
	return out;
}

std::string ErrAt( std::string_view path, int line, const std::string &msg ) {
	return std::string( path ) + ":" + std::to_string( line ) + ": " + msg;
}

bool ParseFloatToken( const std::string &s, float &out ) {
	if ( s.empty() ) {
		return false;
	}
	char *end = nullptr;
	const float v = std::strtof( s.c_str(), &end );
	if ( end == s.c_str() || *end != '\0' ) {
		return false;
	}
	out = v;
	return true;
}

bool ParseIntToken( const std::string &s, int32_t &out ) {
	if ( s.empty() ) {
		return false;
	}
	char *end = nullptr;
	const long long v = std::strtoll( s.c_str(), &end, 10 );
	if ( end == s.c_str() || *end != '\0' ) {
		float fv = 0.0f;
		if ( !ParseFloatToken( s, fv ) ) {
			return false;
		}
		out = static_cast<int32_t>( fv );
		return true;
	}
	out = static_cast<int32_t>( v );
	return true;
}

bool ParseVec3Item( const dfscript::Item &it, Vec3 &out ) {
	if ( !it.bVector || it.vec.size() != 3 ) {
		return false;
	}
	return ParseFloatToken( it.vec[0], out.x ) &&
		   ParseFloatToken( it.vec[1], out.y ) &&
		   ParseFloatToken( it.vec[2], out.z );
}

bool ParseRangeF( const dfscript::Node &n, RangeF &out ) {
	if ( n.items.empty() || n.items.size() > 2 ) {
		return false;
	}
	float a = 0.0f, b = 0.0f;
	if ( n.items[0].bVector || !ParseFloatToken( n.items[0].text, a ) ) {
		return false;
	}
	if ( n.items.size() == 2 ) {
		if ( n.items[1].bVector || !ParseFloatToken( n.items[1].text, b ) ) {
			return false;
		}
		out.Set( a, b );
	} else {
		out.Set( a );
	}
	return true;
}

bool ParseRangeInt( const dfscript::Node &n, RangeInt &out ) {
	if ( n.items.empty() || n.items.size() > 2 ) {
		return false;
	}
	int32_t a = 0, b = 0;
	if ( n.items[0].bVector || !ParseIntToken( n.items[0].text, a ) ) {
		return false;
	}
	if ( n.items.size() == 2 ) {
		if ( n.items[1].bVector || !ParseIntToken( n.items[1].text, b ) ) {
			return false;
		}
		out.Set( a, b );
	} else {
		out.Set( a );
	}
	return true;
}

bool ParseRangeVec3( const dfscript::Node &n, RangeVec3 &out ) {
	if ( n.items.empty() || n.items.size() > 2 ) {
		return false;
	}
	Vec3 a{}, b{};
	if ( !ParseVec3Item( n.items[0], a ) ) {
		return false;
	}
	if ( n.items.size() == 2 ) {
		if ( !ParseVec3Item( n.items[1], b ) ) {
			return false;
		}
		out.Set( a, b );
	} else {
		out.Set( a );
	}
	return true;
}

PrimType ParsePrimType( std::string_view sv ) {
	const std::string t = ToLower( sv );
	if ( t == "particle" )         return PrimType::Particle;
	if ( t == "line" )             return PrimType::Line;
	if ( t == "tail" )             return PrimType::Tail;
	if ( t == "sound" )            return PrimType::Sound;
	if ( t == "cylinder" )         return PrimType::Cylinder;
	if ( t == "electricity" )      return PrimType::Electricity;
	if ( t == "emitter" )          return PrimType::Emitter;
	if ( t == "decal" )            return PrimType::Decal;
	if ( t == "orientedparticle" || t == "oriented_particle" ) return PrimType::OrientedParticle;
	if ( t == "fxrunner" || t == "fx_runner" )                 return PrimType::FxRunner;
	if ( t == "light" )            return PrimType::Light;
	if ( t == "camerashake" || t == "camera_shake" )           return PrimType::CameraShake;
	if ( t == "flash" || t == "screenflash" || t == "screen_flash" ) return PrimType::ScreenFlash;
	if ( t == "debris" )           return PrimType::Debris;
	return PrimType::None;
}

bool ParseDebrisMaterial( std::string_view sv, DebrisMaterial &out ) {
	const std::string k = ToLower( sv );
	if ( k == "rock" || k == "stone" )   { out = DebrisMaterial::Rock; return true; }
	if ( k == "metal" )                  { out = DebrisMaterial::Metal; return true; }
	if ( k == "wood" || k == "crate" )   { out = DebrisMaterial::Wood; return true; }
	if ( k == "concrete" || k == "rubble" ) { out = DebrisMaterial::Concrete; return true; }
	if ( k == "glass" )                  { out = DebrisMaterial::Glass; return true; }
	return false;
}

bool ParseCurveFlagToken( std::string_view sv, uint32_t &bits ) {
	const std::string k = ToLower( sv );
	if ( k == "linear" )    { bits |= curve_flags::kLinear; return true; }
	if ( k == "nonlinear" ) { bits |= curve_flags::kNonlinear; return true; }
	if ( k == "wave" )      { bits |= curve_flags::kWave; return true; }
	if ( k == "clamp" )     { bits |= curve_flags::kClamp; return true; }
	if ( k == "rand" )      { bits |= curve_flags::kRand; return true; }
	return false;
}

bool ParsePrimFlagToken( std::string_view sv, uint32_t &bits ) {
	const std::string k = ToLower( sv );
	if ( k == "use_alpha" || k == "usealpha" )                   { bits |= prim_flags::kUseAlpha; return true; }
	if ( k == "use_physics" || k == "usephysics" )               { bits |= prim_flags::kUsePhysics; return true; }
	if ( k == "use_model" || k == "usemodel" )                   { bits |= prim_flags::kUseModel; return true; }
	if ( k == "use_bbox" || k == "usebbox" )                     { bits |= prim_flags::kUseBBox; return true; }
	if ( k == "apply_physics" || k == "applyphysics" )           { bits |= prim_flags::kApplyPhysics; return true; }
	if ( k == "kill_on_impact" || k == "killonimpact" || k == "impactkills" ) { bits |= prim_flags::kKillOnImpact; return true; }
	if ( k == "impact_fx" || k == "impactfx" )                   { bits |= prim_flags::kImpactFx; return true; }
	if ( k == "death_fx" || k == "deathfx" )                     { bits |= prim_flags::kDeathFx; return true; }
	if ( k == "emit_fx" || k == "emitfx" )                       { bits |= prim_flags::kEmitFx; return true; }
	if ( k == "depth_hack" || k == "depthhack" )                 { bits |= prim_flags::kDepthHack; return true; }
	if ( k == "relative" )                                       { bits |= prim_flags::kRelative; return true; }
	if ( k == "set_shader_time" || k == "setshadertime" )        { bits |= prim_flags::kSetShaderTime; return true; }
	if ( k == "expensive_physics" || k == "expensivephysics" )   { bits |= prim_flags::kExpensivePhysics; return true; }
	if ( k == "taper" )                                          { bits |= prim_flags::kTaper; return true; }
	if ( k == "branch" )                                         { bits |= prim_flags::kBranch; return true; }
	if ( k == "grow" )                                           { bits |= prim_flags::kGrow; return true; }
	if ( k == "g2_collide" || k == "g2collide" || k == "ghoul2collision" ) {
		bits |= ( prim_flags::kG2Collide | prim_flags::kApplyPhysics | prim_flags::kExpensivePhysics );
		return true;
	}
	if ( k == "g2_decals" || k == "g2decals" || k == "ghoul2decals" ) { bits |= prim_flags::kG2Decals; return true; }
	if ( k == "use_particles" || k == "useparticles" )           { bits |= prim_flags::kUseParticles; return true; }
	if ( k == "non_random" || k == "nonrandom" )                 { bits |= prim_flags::kNonRandom; return true; }
	return false;
}

bool ParseSpawnFlagToken( std::string_view sv, uint32_t &bits ) {
	const std::string k = ToLower( sv );
	if ( k == "org_on_sphere" || k == "orgonsphere" )                   { bits |= spawn_flags::kOrgOnSphere; return true; }
	if ( k == "axis_from_sphere" || k == "axisfromsphere" )             { bits |= spawn_flags::kAxisFromSphere; return true; }
	if ( k == "org_on_cylinder" || k == "orgoncylinder" )               { bits |= spawn_flags::kOrgOnCylinder; return true; }
	if ( k == "org2_from_trace" || k == "org2fromtrace" )               { bits |= spawn_flags::kOrg2FromTrace; return true; }
	if ( k == "trace_impact_fx" || k == "traceimpactfx" )               { bits |= spawn_flags::kTraceImpactFx; return true; }
	if ( k == "org2_is_offset" || k == "org2isoffset" )                 { bits |= spawn_flags::kOrg2IsOffset; return true; }
	if ( k == "cheap_org" || k == "cheaporgcalc" )                      { bits |= spawn_flags::kCheapOrgCalc; return true; }
	if ( k == "cheap_org2" || k == "cheaporg2calc" )                    { bits |= spawn_flags::kCheapOrg2Calc; return true; }
	if ( k == "vel_absolute" || k == "velisabsolute" || k == "absolutevel" ) { bits |= spawn_flags::kVelIsAbsolute; return true; }
	if ( k == "accel_absolute" || k == "accelisabsolute" || k == "absoluteaccel" ) { bits |= spawn_flags::kAccelIsAbsolute; return true; }
	if ( k == "rand_rot_fwd" || k == "randrotaroundfwd" )               { bits |= spawn_flags::kRandRotAroundFwd; return true; }
	if ( k == "even_distribution" || k == "evendistribution" )          { bits |= spawn_flags::kEvenDistribution; return true; }
	if ( k == "rgb_component_interp" || k == "rgbcomponentinterp" || k == "rgbcomponentinterpolation" ) {
		bits |= spawn_flags::kRgbComponentInterp;
		return true;
	}
	if ( k == "affected_by_wind" || k == "affectedbywind" )             { bits |= spawn_flags::kAffectedByWind; return true; }
	if ( k == "snd_less_atten" || k == "sndlessattenuation" || k == "lessattenuation" ) {
		bits |= spawn_flags::kSndLessAttenuation;
		return true;
	}
	return false;
}

bool ParseScalarCurveBlock(
	const dfscript::Node &blk,
	std::string_view path,
	RangeF &startRange,
	RangeF &endRange,
	RangeF &parm,
	uint32_t &flagsOut,
	std::string &outError )
{
	for ( const dfscript::Node &child : blk.kids ) {
		if ( child.bBlock ) {
			outError = ErrAt( path, child.line, "unexpected nested block '" + child.name + "' inside curve" );
			return false;
		}
		const std::string key = ToLower( child.name );
		if ( key == "start" ) {
			if ( !ParseRangeF( child, startRange ) ) {
				outError = ErrAt( path, child.line, "invalid curve start value" );
				return false;
			}
		} else if ( key == "end" ) {
			if ( !ParseRangeF( child, endRange ) ) {
				outError = ErrAt( path, child.line, "invalid curve end value" );
				return false;
			}
		} else if ( key == "parm" || key == "parms" ) {
			if ( !ParseRangeF( child, parm ) ) {
				outError = ErrAt( path, child.line, "invalid curve parm value" );
				return false;
			}
		} else if ( key == "flags" || key == "flag" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( it.bVector || !ParseCurveFlagToken( it.text, flagsOut ) ) {
					outError = ErrAt( path, child.line, "unknown curve flag '" + it.text + "'" );
					return false;
				}
			}
		} else {
			outError = ErrAt( path, child.line, "unknown curve key '" + child.name + "'" );
			return false;
		}
	}
	return true;
}

bool ParseRgbCurveBlock(
	const dfscript::Node &blk,
	std::string_view path,
	RangeVec3 &startRange,
	RangeVec3 &endRange,
	RangeF &parm,
	uint32_t &flagsOut,
	std::string &outError )
{
	for ( const dfscript::Node &child : blk.kids ) {
		if ( child.bBlock ) {
			outError = ErrAt( path, child.line, "unexpected nested block '" + child.name + "' inside rgb curve" );
			return false;
		}
		const std::string key = ToLower( child.name );
		if ( key == "start" ) {
			if ( !ParseRangeVec3( child, startRange ) ) {
				outError = ErrAt( path, child.line, "invalid rgb start vector" );
				return false;
			}
		} else if ( key == "end" ) {
			if ( !ParseRangeVec3( child, endRange ) ) {
				outError = ErrAt( path, child.line, "invalid rgb end vector" );
				return false;
			}
		} else if ( key == "parm" || key == "parms" ) {
			if ( !ParseRangeF( child, parm ) ) {
				outError = ErrAt( path, child.line, "invalid rgb parm value" );
				return false;
			}
		} else if ( key == "flags" || key == "flag" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( it.bVector || !ParseCurveFlagToken( it.text, flagsOut ) ) {
					outError = ErrAt( path, child.line, "unknown rgb curve flag '" + it.text + "'" );
					return false;
				}
			}
		} else {
			outError = ErrAt( path, child.line, "unknown rgb key '" + child.name + "'" );
			return false;
		}
	}
	return true;
}

bool ParsePrimitiveBlock(
	const dfscript::Node &blk,
	std::string_view path,
	const ParseCallbacks &cb,
	PrimitiveDesc &out,
	std::string &outError )
{
	out = PrimitiveDesc{};
	out.name = blk.name;

	for ( const dfscript::Node &child : blk.kids ) {
		const std::string key = ToLower( child.name );
		if ( child.bBlock ) {
			if ( key == "size" || key == "width" ) {
				if ( !ParseScalarCurveBlock( child, path, out.sizeStart, out.sizeEnd, out.sizeParm, out.sizeFlags, outError ) )
					return false;
			} else if ( key == "size2" || key == "width2" ) {
				if ( !ParseScalarCurveBlock( child, path, out.size2Start, out.size2End, out.size2Parm, out.size2Flags, outError ) )
					return false;
			} else if ( key == "length" || key == "height" ) {
				if ( !ParseScalarCurveBlock( child, path, out.lengthStart, out.lengthEnd, out.lengthParm, out.lengthFlags, outError ) )
					return false;
			} else if ( key == "alpha" ) {
				if ( !ParseScalarCurveBlock( child, path, out.alphaStart, out.alphaEnd, out.alphaParm, out.alphaFlags, outError ) )
					return false;
			} else if ( key == "rgb" ) {
				if ( !ParseRgbCurveBlock( child, path, out.rgbStart, out.rgbEnd, out.rgbParm, out.rgbFlags, outError ) )
					return false;
			} else {
				outError = ErrAt( path, child.line, "unknown primitive sub-block '" + child.name + "'" );
				return false;
			}
			continue;
		}

		if ( key == "type" ) {
			if ( child.items.size() != 1 || child.items[0].bVector ) {
				outError = ErrAt( path, child.line, "type expects a single identifier" );
				return false;
			}
			out.type = ParsePrimType( child.items[0].text );
			if ( out.type == PrimType::None ) {
				outError = ErrAt( path, child.line, "unknown primitive type '" + child.items[0].text + "'" );
				return false;
			}
		} else if ( key == "name" ) {
			if ( child.items.size() == 1 && !child.items[0].bVector ) {
				out.name = child.items[0].text;
			}
		} else if ( key == "count" ) {
			if ( !ParseRangeInt( child, out.spawnCount ) ) {
				outError = ErrAt( path, child.line, "invalid count" );
				return false;
			}
		} else if ( key == "delay" ) {
			RangeInt ms{};
			if ( !ParseRangeInt( child, ms ) ) {
				outError = ErrAt( path, child.line, "invalid delay" );
				return false;
			}
			const int64_t loUs = std::clamp<int64_t>( static_cast<int64_t>( ms.minVal ) * 1000LL, 0LL, std::numeric_limits<int32_t>::max() );
			const int64_t hiUs = std::clamp<int64_t>( static_cast<int64_t>( ms.maxVal ) * 1000LL, 0LL, std::numeric_limits<int32_t>::max() );
			out.spawnDelayUs.Set( static_cast<int32_t>( loUs ), static_cast<int32_t>( hiUs ) );
		} else if ( key == "life" ) {
			RangeInt ms{};
			if ( !ParseRangeInt( child, ms ) ) {
				outError = ErrAt( path, child.line, "invalid life" );
				return false;
			}
			const int64_t loUs = std::clamp<int64_t>( static_cast<int64_t>( ms.minVal ) * 1000LL, 0LL, std::numeric_limits<int32_t>::max() );
			const int64_t hiUs = std::clamp<int64_t>( static_cast<int64_t>( ms.maxVal ) * 1000LL, 0LL, std::numeric_limits<int32_t>::max() );
			out.lifeUs.Set( static_cast<int32_t>( loUs ), static_cast<int32_t>( hiUs ) );
			out.lifeNamed = true;
		} else if ( key == "cull_range" || key == "cullrange" ) {
			float r = 0.0f;
			if ( child.items.size() != 1 || !ParseFloatToken( child.items[0].text, r ) ) {
				outError = ErrAt( path, child.line, "invalid cull_range" );
				return false;
			}
			out.cullRangeSq = r * r;
		} else if ( key == "origin" ) {
			if ( !ParseRangeVec3( child, out.origin1 ) ) {
				outError = ErrAt( path, child.line, "invalid origin" );
				return false;
			}
		} else if ( key == "origin2" ) {
			if ( !ParseRangeVec3( child, out.origin2 ) ) {
				outError = ErrAt( path, child.line, "invalid origin2" );
				return false;
			}
		} else if ( key == "velocity" || key == "vel" ) {
			if ( !ParseRangeVec3( child, out.velocity ) ) {
				outError = ErrAt( path, child.line, "invalid velocity" );
				return false;
			}
		} else if ( key == "accel" || key == "acceleration" ) {
			if ( !ParseRangeVec3( child, out.accel ) ) {
				outError = ErrAt( path, child.line, "invalid accel" );
				return false;
			}
		} else if ( key == "wind" ) {
			if ( !ParseRangeVec3( child, out.wind ) ) {
				outError = ErrAt( path, child.line, "invalid wind" );
				return false;
			}
		} else if ( key == "angle" || key == "angles" ) {
			if ( !ParseRangeVec3( child, out.angle ) ) {
				outError = ErrAt( path, child.line, "invalid angle" );
				return false;
			}
		} else if ( key == "angle_delta" || key == "angledelta" ) {
			if ( !ParseRangeVec3( child, out.angleDelta ) ) {
				outError = ErrAt( path, child.line, "invalid angle_delta" );
				return false;
			}
		} else if ( key == "min" ) {
			if ( child.items.size() != 1 || !ParseVec3Item( child.items[0], out.bboxMin ) ) {
				outError = ErrAt( path, child.line, "invalid min bbox vector" );
				return false;
			}
			out.flags |= ( prim_flags::kUseBBox | prim_flags::kApplyPhysics );
		} else if ( key == "max" ) {
			if ( child.items.size() != 1 || !ParseVec3Item( child.items[0], out.bboxMax ) ) {
				outError = ErrAt( path, child.line, "invalid max bbox vector" );
				return false;
			}
			out.flags |= ( prim_flags::kUseBBox | prim_flags::kApplyPhysics );
		} else if ( key == "gravity" ) {
			if ( !ParseRangeF( child, out.gravity ) ) {
				outError = ErrAt( path, child.line, "invalid gravity" );
				return false;
			}
		} else if ( key == "bounce" || key == "elasticity" || key == "intensity" ) {
			if ( !ParseRangeF( child, out.bounce ) ) {
				outError = ErrAt( path, child.line, "invalid bounce/intensity" );
				return false;
			}
		} else if ( key == "density" ) {
			if ( !ParseRangeF( child, out.density ) ) {
				outError = ErrAt( path, child.line, "invalid density" );
				return false;
			}
		} else if ( key == "variance" ) {
			if ( !ParseRangeF( child, out.variance ) ) {
				outError = ErrAt( path, child.line, "invalid variance" );
				return false;
			}
		} else if ( key == "chaos" ) {
			RangeF r{};
			if ( !ParseRangeF( child, r ) ) {
				outError = ErrAt( path, child.line, "invalid chaos" );
				return false;
			}
			out.chaos = r.minVal;
		} else if ( key == "rotation" ) {
			if ( !ParseRangeF( child, out.rotation ) ) {
				outError = ErrAt( path, child.line, "invalid rotation" );
				return false;
			}
		} else if ( key == "rotation_delta" || key == "rotationdelta" ) {
			if ( !ParseRangeF( child, out.rotationDelta ) ) {
				outError = ErrAt( path, child.line, "invalid rotation_delta" );
				return false;
			}
		} else if ( key == "st_scale" || key == "stscale" ) {
			RangeF r{};
			if ( !ParseRangeF( child, r ) ) {
				outError = ErrAt( path, child.line, "invalid st_scale" );
				return false;
			}
			out.stScale = r.minVal;
		} else if ( key == "radius" ) {
			if ( !ParseRangeF( child, out.radius ) ) {
				outError = ErrAt( path, child.line, "invalid radius" );
				return false;
			}
		} else if ( key == "height" ) {
			if ( !ParseRangeF( child, out.height ) ) {
				outError = ErrAt( path, child.line, "invalid height" );
				return false;
			}
		} else if ( key == "flags" || key == "flag" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( it.bVector || !ParsePrimFlagToken( it.text, out.flags ) ) {
					outError = ErrAt( path, child.line, "unknown primitive flag '" + it.text + "'" );
					return false;
				}
			}
		} else if ( key == "spawn_flags" || key == "spawnflags" || key == "spawn_flag" || key == "spawnflag" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( it.bVector || !ParseSpawnFlagToken( it.text, out.spawnFlags ) ) {
					outError = ErrAt( path, child.line, "unknown spawn flag '" + it.text + "'" );
					return false;
				}
			}
		} else if ( key == "materials" || key == "shaders" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( !it.bVector && !it.text.empty() ) {
					const MaterialHandle h = cb.registerMaterial ? cb.registerMaterial( it.text ) : 1;
					out.materials.Add( h );
				}
			}
		} else if ( key == "models" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( !it.bVector && !it.text.empty() ) {
					const ModelHandle h = cb.registerModel ? cb.registerModel( it.text ) : 1;
					out.models.Add( h );
				}
			}
		} else if ( key == "sounds" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( !it.bVector && !it.text.empty() ) {
					const SoundHandle h = cb.registerSound ? cb.registerSound( it.text ) : 1;
					out.sounds.Add( h );
				}
			}
		} else if ( key == "impact_fx" || key == "impactfx" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( !it.bVector && !it.text.empty() ) {
					const EffectId h = cb.registerEffect ? cb.registerEffect( it.text ) : 1;
					out.impactFx.Add( h );
				}
			}
			if ( !out.impactFx.Empty() ) {
				out.flags |= ( prim_flags::kImpactFx | prim_flags::kApplyPhysics );
			}
		} else if ( key == "death_fx" || key == "deathfx" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( !it.bVector && !it.text.empty() ) {
					const EffectId h = cb.registerEffect ? cb.registerEffect( it.text ) : 1;
					out.deathFx.Add( h );
				}
			}
			if ( !out.deathFx.Empty() ) {
				out.flags |= prim_flags::kDeathFx;
			}
		} else if ( key == "emit_fx" || key == "emitfx" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( !it.bVector && !it.text.empty() ) {
					const EffectId h = cb.registerEffect ? cb.registerEffect( it.text ) : 1;
					out.emitFx.Add( h );
				}
			}
			if ( !out.emitFx.Empty() ) {
				out.flags |= prim_flags::kEmitFx;
			}
		} else if ( key == "play_fx" || key == "playfx" ) {
			for ( const dfscript::Item &it : child.items ) {
				if ( !it.bVector && !it.text.empty() ) {
					const EffectId h = cb.registerEffect ? cb.registerEffect( it.text ) : 1;
					out.playFx.Add( h );
				}
			}
		} else if ( key == "flipbook" ) {
			// VOL-12: flipbook: (cols, rows, fps)
			Vec3 fb{};
			if ( child.items.size() != 1 || !ParseVec3Item( child.items[0], fb ) ) {
				outError = ErrAt( path, child.line, "flipbook expects (cols, rows, fps)" );
				return false;
			}
			out.flipbookCols = static_cast<uint16_t>( std::clamp( static_cast<int>( fb.x ), 1, 64 ) );
			out.flipbookRows = static_cast<uint16_t>( std::clamp( static_cast<int>( fb.y ), 1, 64 ) );
			out.flipbookFps = std::max( fb.z, 0.0f );
		} else if ( key == "erosion" ) {
			// VOL-12: erosion: start [, end] (preserves direction, e.g. 0.0 -> 0.85 or 0.5 -> 0.0)
			if ( child.items.empty() || child.items.size() > 2 || child.items[0].bVector ) {
				outError = ErrAt( path, child.line, "invalid erosion" );
				return false;
			}
			float a = 0.0f, b = 0.0f;
			if ( !ParseFloatToken( child.items[0].text, a ) ) {
				outError = ErrAt( path, child.line, "invalid erosion" );
				return false;
			}
			b = a;
			if ( child.items.size() == 2 ) {
				if ( child.items[1].bVector || !ParseFloatToken( child.items[1].text, b ) ) {
					outError = ErrAt( path, child.line, "invalid erosion" );
					return false;
				}
			}
			out.erosionStart = a;
			out.erosionEnd = b;
		} else if ( key == "distortion" ) {
			RangeF r{};
			if ( !ParseRangeF( child, r ) ) {
				outError = ErrAt( path, child.line, "invalid distortion" );
				return false;
			}
			out.distortion = std::max( r.minVal, 0.0f );
		} else if ( key == "emissive" ) {
			RangeF r{};
			if ( !ParseRangeF( child, r ) ) {
				outError = ErrAt( path, child.line, "invalid emissive" );
				return false;
			}
			out.emissive = std::max( r.minVal, 0.0f );
		} else if ( key == "soft_distance" ) {
			RangeF r{};
			if ( !ParseRangeF( child, r ) ) {
				outError = ErrAt( path, child.line, "invalid soft_distance" );
				return false;
			}
			out.softDistance = r.minVal;
		} else if ( key == "min_profile" ) {
			if ( child.items.size() != 1 || child.items[0].bVector ) {
				outError = ErrAt( path, child.line, "min_profile expects df1|df2|df3|df4" );
				return false;
			}
			const Profile p = ParseProfile( child.items[0].text );
			if ( p == Profile::Unspecified ) {
				outError = ErrAt( path, child.line, "unknown min_profile '" + child.items[0].text + "'" );
				return false;
			}
			out.minProfile = p;
		} else if ( key == "max_profile" ) {
			if ( child.items.size() != 1 || child.items[0].bVector ) {
				outError = ErrAt( path, child.line, "max_profile expects df1|df2|df3|df4" );
				return false;
			}
			const Profile p = ParseProfile( child.items[0].text );
			if ( p == Profile::Unspecified ) {
				outError = ErrAt( path, child.line, "unknown max_profile '" + child.items[0].text + "'" );
				return false;
			}
			out.maxProfile = p;
		} else if ( key == "blackbody" ) {
			RangeF r{};
			if ( !ParseRangeF( child, r ) ) {
				outError = ErrAt( path, child.line, "invalid blackbody" );
				return false;
			}
			out.blackbody = std::clamp( r.minVal, 0.0f, 1.0f );
		} else if ( key == "inner_glow" ) {
			// FX-19: inner_glow: start [, end] (preserves decay direction, e.g. 1.2, 0.0)
			if ( child.items.empty() || child.items.size() > 2 || child.items[0].bVector ) {
				outError = ErrAt( path, child.line, "invalid inner_glow" );
				return false;
			}
			float a = 0.0f, b = 0.0f;
			if ( !ParseFloatToken( child.items[0].text, a ) ) {
				outError = ErrAt( path, child.line, "invalid inner_glow" );
				return false;
			}
			b = a;
			if ( child.items.size() == 2 ) {
				if ( child.items[1].bVector || !ParseFloatToken( child.items[1].text, b ) ) {
					outError = ErrAt( path, child.line, "invalid inner_glow" );
					return false;
				}
			}
			out.innerGlowStart = std::max( a, 0.0f );
			out.innerGlowEnd = std::max( b, 0.0f );
		} else if ( key == "debris_material" ) {
			if ( child.items.size() != 1 || child.items[0].bVector ||
			     !ParseDebrisMaterial( child.items[0].text, out.debrisMaterial ) ) {
				outError = ErrAt( path, child.line, "invalid debris_material (metal|rock|wood|concrete|glass)" );
				return false;
			}
		} else if ( key == "debris_radius" ) {
			RangeF r{};
			if ( !ParseRangeF( child, r ) ) {
				outError = ErrAt( path, child.line, "invalid debris_radius" );
				return false;
			}
			out.debrisRadius = std::max( r.minVal, 4.0f );
		} else if ( key == "debris_intensity" ) {
			RangeF r{};
			if ( !ParseRangeF( child, r ) ) {
				outError = ErrAt( path, child.line, "invalid debris_intensity" );
				return false;
			}
			out.debrisIntensity = std::clamp( r.minVal, 0.1f, 4.0f );
		} else if ( key == "debris_hot_embers" ) {
			int32_t v = 1;
			if ( child.items.size() != 1 || !ParseIntToken( child.items[0].text, v ) ) {
				outError = ErrAt( path, child.line, "invalid debris_hot_embers" );
				return false;
			}
			out.debrisHotEmbers = ( v != 0 );
		} else {
			outError = ErrAt( path, child.line, "unknown primitive key '" + child.name + "'" );
			return false;
		}
	}

	if ( out.type == PrimType::None ) {
		outError = ErrAt( path, blk.line, "primitive block '" + blk.name + "' is missing required 'type'" );
		return false;
	}

	// Fold per-channel curve flags into out.flags using the standard bit layout.
	out.flags |= ( out.alphaFlags & curve_flags::kMask ) << prim_flags::kAlphaShift;
	out.flags |= ( out.rgbFlags & curve_flags::kMask ) << prim_flags::kRgbShift;
	out.flags |= ( out.sizeFlags & curve_flags::kMask ) << prim_flags::kSizeShift;
	if ( out.type == PrimType::Tail ) {
		out.flags |= ( out.lengthFlags & curve_flags::kMask ) << prim_flags::kLengthShift;
	} else {
		out.flags |= ( out.size2Flags & curve_flags::kMask ) << prim_flags::kSize2Shift;
	}

	return true;
}

} // namespace

bool ParseEffectDfscript(
	std::string_view text,
	std::string_view path,
	const ParseCallbacks &cb,
	EffectDesc &outEffect,
	std::string &outError )
{
	outEffect = EffectDesc{};
	outEffect.inUse = true;
	outEffect.repeatDelayUs = 300000;
	outError.clear();

	dfscript::File file;
	if ( !dfscript::Parse( text.data(), text.size(), std::string( path ), file, outError ) ) {
		return false;
	}
	if ( file.kind != dfscript::Kind::Data ) {
		outError = ErrAt( path, 2, "effect .dfscript must have '@kind data'" );
		return false;
	}

	const dfscript::Node *effectSec = nullptr;
	for ( const dfscript::Node &sec : file.sections ) {
		if ( ToLower( sec.name ) == "effect" ) {
			effectSec = &sec;
			break;
		}
	}
	if ( !effectSec ) {
		outError = ErrAt( path, 1, "missing top-level 'effect { ... }' section" );
		return false;
	}

	for ( const dfscript::Node &child : effectSec->kids ) {
		if ( child.bBlock ) {
			PrimitiveDesc prim;
			if ( !ParsePrimitiveBlock( child, path, cb, prim, outError ) ) {
				return false;
			}
			outEffect.primitives.push_back( std::move( prim ) );
		} else {
			const std::string key = ToLower( child.name );
			if ( key == "repeat_delay" || key == "repeatdelay" ) {
				int32_t ms = 300;
				if ( child.items.size() != 1 || !ParseIntToken( child.items[0].text, ms ) ) {
					outError = ErrAt( path, child.line, "invalid repeat_delay" );
					return false;
				}
				outEffect.repeatDelayUs = static_cast<int64_t>( ms ) * 1000;
			} else if ( key == "profile" ) {
				if ( child.items.size() != 1 || child.items[0].bVector ) {
					outError = ErrAt( path, child.line, "profile expects df1|df2|df3|df4" );
					return false;
				}
				const Profile p = ParseProfile( child.items[0].text );
				if ( p == Profile::Unspecified ) {
					outError = ErrAt( path, child.line, "unknown profile '" + child.items[0].text + "'" );
					return false;
				}
				outEffect.targetProfile = p;
			} else {
				outError = ErrAt( path, child.line, "unknown effect key '" + child.name + "'" );
				return false;
			}
		}
	}

	return true;
}

} // namespace dffx
