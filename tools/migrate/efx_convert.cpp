/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/efx_convert.h"
#include "core/dfscript.h"

#include <cctype>
#include <sstream>
#include <string>
#include <vector>

namespace df3migrate {

namespace {

std::string ToLower( std::string_view s ) {
	std::string out;
	out.reserve( s.size() );
	for ( char c : s ) {
		out.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ) );
	}
	return out;
}

struct EfxLexer {
	std::string_view src;
	size_t pos = 0;
	int line = 1;

	void SkipWsAndComments() {
		while ( pos < src.size() ) {
			const char c = src[pos];
			if ( c == '\n' ) {
				++line;
				++pos;
			} else if ( std::isspace( static_cast<unsigned char>( c ) ) ) {
				++pos;
			} else if ( c == '/' && pos + 1 < src.size() && src[pos + 1] == '/' ) {
				pos += 2;
				while ( pos < src.size() && src[pos] != '\n' ) {
					++pos;
				}
			} else if ( c == '/' && pos + 1 < src.size() && src[pos + 1] == '*' ) {
				pos += 2;
				while ( pos + 1 < src.size() && !( src[pos] == '*' && src[pos + 1] == '/' ) ) {
					if ( src[pos] == '\n' ) ++line;
					++pos;
				}
				if ( pos + 1 < src.size() ) pos += 2;
			} else {
				break;
			}
		}
	}

	bool NextToken( std::string &out, int &tokLine ) {
		SkipWsAndComments();
		if ( pos >= src.size() ) {
			return false;
		}
		tokLine = line;
		const char c = src[pos];
		if ( c == '{' || c == '}' || c == '[' || c == ']' ) {
			out.assign( 1, c );
			++pos;
			return true;
		}
		if ( c == '"' ) {
			++pos;
			out.clear();
			while ( pos < src.size() && src[pos] != '"' ) {
				if ( src[pos] == '\n' ) ++line;
				out.push_back( src[pos++] );
			}
			if ( pos < src.size() && src[pos] == '"' ) {
				++pos;
			}
			return true;
		}
		const size_t start = pos;
		while ( pos < src.size() ) {
			const char ch = src[pos];
			if ( std::isspace( static_cast<unsigned char>( ch ) ) ||
				 ch == '{' || ch == '}' || ch == '[' || ch == ']' )
			{
				break;
			}
			if ( ch == '/' && pos + 1 < src.size() && ( src[pos + 1] == '/' || src[pos + 1] == '*' ) ) {
				break;
			}
			++pos;
		}
		out.assign( src.substr( start, pos - start ) );
		return !out.empty();
	}

	// Read remaining tokens on the SAME line (for key val1 val2 ...).
	void ReadLineTokens( std::vector<std::string> &out ) {
		out.clear();
		while ( pos < src.size() ) {
			while ( pos < src.size() && ( src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r' ) ) {
				++pos;
			}
			if ( pos >= src.size() || src[pos] == '\n' ) {
				break;
			}
			if ( src[pos] == '/' && pos + 1 < src.size() && src[pos + 1] == '/' ) {
				while ( pos < src.size() && src[pos] != '\n' ) ++pos;
				break;
			}
			if ( src[pos] == '{' || src[pos] == '}' || src[pos] == '[' || src[pos] == ']' ) {
				break;
			}
			std::string tok;
			int dummyLine = 0;
			if ( !NextToken( tok, dummyLine ) ) {
				break;
			}
			out.push_back( std::move( tok ) );
		}
	}

	// Peek next non-whitespace char without advancing.
	char PeekNextChar() {
		const size_t savedPos = pos;
		const int savedLine = line;
		SkipWsAndComments();
		const char ch = ( pos < src.size() ) ? src[pos] : '\0';
		pos = savedPos;
		line = savedLine;
		return ch;
	}
};

std::string MapPrimType( const std::string &low ) {
	if ( low == "particle" ) return "particle";
	if ( low == "line" ) return "line";
	if ( low == "tail" ) return "tail";
	if ( low == "sound" ) return "sound";
	if ( low == "cylinder" ) return "cylinder";
	if ( low == "electricity" ) return "electricity";
	if ( low == "emitter" ) return "emitter";
	if ( low == "decal" ) return "decal";
	if ( low == "orientedparticle" ) return "oriented_particle";
	if ( low == "fxrunner" ) return "fx_runner";
	if ( low == "light" ) return "light";
	if ( low == "camerashake" ) return "camera_shake";
	if ( low == "flash" ) return "flash";
	return {};
}

std::string MapPrimFlag( const std::string &low ) {
	if ( low == "usealpha" ) return "use_alpha";
	if ( low == "usephysics" ) return "use_physics";
	if ( low == "usemodel" ) return "use_model";
	if ( low == "usebbox" ) return "use_bbox";
	if ( low == "applyphysics" ) return "apply_physics";
	if ( low == "killonimpact" || low == "impactkills" ) return "kill_on_impact";
	if ( low == "impactfx" ) return "impact_fx";
	if ( low == "deathfx" ) return "death_fx";
	if ( low == "emitfx" ) return "emit_fx";
	if ( low == "depthhack" ) return "depth_hack";
	if ( low == "relative" ) return "relative";
	if ( low == "setshadertime" ) return "set_shader_time";
	if ( low == "expensivephysics" ) return "expensive_physics";
	if ( low == "taper" ) return "taper";
	if ( low == "branch" ) return "branch";
	if ( low == "grow" ) return "grow";
	if ( low == "g2collide" || low == "ghoul2collision" ) return "g2_collide";
	if ( low == "g2decals" || low == "ghoul2decals" ) return "g2_decals";
	if ( low == "useparticles" ) return "use_particles";
	if ( low == "nonrandom" ) return "non_random";
	return {};
}

std::string MapSpawnFlag( const std::string &low ) {
	if ( low == "orgonsphere" ) return "org_on_sphere";
	if ( low == "axisfromsphere" ) return "axis_from_sphere";
	if ( low == "orgoncylinder" ) return "org_on_cylinder";
	if ( low == "org2fromtrace" ) return "org2_from_trace";
	if ( low == "traceimpactfx" ) return "trace_impact_fx";
	if ( low == "org2isoffset" ) return "org2_is_offset";
	if ( low == "cheaporgcalc" ) return "cheap_org";
	if ( low == "cheaporg2calc" ) return "cheap_org2";
	if ( low == "velisabsolute" || low == "absolutevel" ) return "vel_absolute";
	if ( low == "accelisabsolute" || low == "absoluteaccel" ) return "accel_absolute";
	if ( low == "randrotaroundfwd" ) return "rand_rot_fwd";
	if ( low == "evendistribution" ) return "even_distribution";
	if ( low == "rgbcomponentinterp" || low == "rgbcomponentinterpolation" ) return "rgb_component_interp";
	if ( low == "affectedbywind" ) return "affected_by_wind";
	if ( low == "sndlessattenuation" || low == "lessattenuation" ) return "snd_less_atten";
	return {};
}

std::string MapCurveFlag( const std::string &low ) {
	if ( low == "linear" || low == "nonlinear" || low == "wave" || low == "clamp" || low == "rand" ) {
		return low;
	}
	return {};
}

std::string FormatRangeScalars( const std::vector<std::string> &vals ) {
	if ( vals.empty() ) return "0";
	if ( vals.size() == 1 ) return vals[0];
	return vals[0] + ", " + vals[1];
}

std::string FormatRangeVec3( const std::vector<std::string> &vals ) {
	if ( vals.size() >= 6 ) {
		return "(" + vals[0] + ", " + vals[1] + ", " + vals[2] + "), (" +
			   vals[3] + ", " + vals[4] + ", " + vals[5] + ")";
	}
	if ( vals.size() >= 3 ) {
		return "(" + vals[0] + ", " + vals[1] + ", " + vals[2] + ")";
	}
	if ( vals.size() == 1 ) {
		return "(" + vals[0] + ", " + vals[0] + ", " + vals[0] + ")";
	}
	return "(0, 0, 0)";
}

std::string SanitizePathValue( const std::string &raw ) {
	std::string out;
	out.reserve( raw.size() );
	for ( char ch : raw ) {
		out.push_back( ch == '\\' ? '/' : ch );
	}
	return out;
}

bool SkipBraceBlock( EfxLexer &lex ) {
	int depth = 1;
	std::string tok;
	int l = 0;
	while ( depth > 0 && lex.NextToken( tok, l ) ) {
		if ( tok == "{" ) ++depth;
		else if ( tok == "}" ) --depth;
	}
	return depth == 0;
}

bool ReadBracketList( EfxLexer &lex, std::vector<std::string> &items ) {
	items.clear();
	std::string tok;
	int l = 0;
	if ( !lex.NextToken( tok, l ) || tok != "[" ) {
		return false;
	}
	while ( lex.NextToken( tok, l ) ) {
		if ( tok == "]" ) {
			return true;
		}
		items.push_back( SanitizePathValue( tok ) );
	}
	return false;
}

bool EmitCurveBlock(
	EfxLexer &lex,
	const std::string &blockName,
	bool isRgb,
	std::ostringstream &out,
	std::string_view srcName,
	std::string &outError )
{
	std::string tok;
	int l = 0;
	if ( !lex.NextToken( tok, l ) || tok != "{" ) {
		outError = std::string( srcName ) + ":" + std::to_string( l ) + ": expected '{' after " + blockName;
		return false;
	}

	std::ostringstream body;
	bool wroteAny = false;
	while ( lex.NextToken( tok, l ) ) {
		if ( tok == "}" ) {
			if ( wroteAny ) {
				out << "\t\t" << blockName << " {\n" << body.str() << "\t\t}\n";
			}
			return true;
		}
		const std::string key = ToLower( tok );
		std::vector<std::string> vals;
		lex.ReadLineTokens( vals );
		if ( key == "start" && !vals.empty() ) {
			body << "\t\t\tstart: " << ( isRgb ? FormatRangeVec3( vals ) : FormatRangeScalars( vals ) ) << "\n";
			wroteAny = true;
		} else if ( key == "end" && !vals.empty() ) {
			body << "\t\t\tend: " << ( isRgb ? FormatRangeVec3( vals ) : FormatRangeScalars( vals ) ) << "\n";
			wroteAny = true;
		} else if ( ( key == "parm" || key == "parms" ) && !vals.empty() ) {
			body << "\t\t\tparm: " << FormatRangeScalars( vals ) << "\n";
			wroteAny = true;
		} else if ( ( key == "flags" || key == "flag" ) && !vals.empty() ) {
			std::vector<std::string> mapped;
			for ( const std::string &v : vals ) {
				const std::string m = MapCurveFlag( ToLower( v ) );
				if ( !m.empty() ) mapped.push_back( m );
			}
			if ( !mapped.empty() ) {
				body << "\t\t\tflags: ";
				for ( size_t i = 0; i < mapped.size(); ++i ) {
					if ( i > 0 ) body << ", ";
					body << mapped[i];
				}
				body << "\n";
				wroteAny = true;
			}
		}
	}

	outError = std::string( srcName ) + ":" + std::to_string( l ) + ": unterminated curve block '" + blockName + "'";
	return false;
}

} // namespace

bool ConvertEfxToDfscript(
	std::string_view efxText,
	std::string_view sourceName,
	std::string &outDfscript,
	std::string &outError )
{
	outDfscript.clear();
	outError.clear();

	EfxLexer lex{ efxText, 0, 1 };
	std::ostringstream out;
	out << "@version 1\n@kind data\n\n";
	out << "# Converted from " << sourceName << "\n";
	out << "effect {\n";

	int primIndex = 0;
	std::string tok;
	int tokLine = 1;
	while ( lex.NextToken( tok, tokLine ) ) {
		const std::string low = ToLower( tok );
		if ( low == "repeatdelay" ) {
			std::vector<std::string> vals;
			lex.ReadLineTokens( vals );
			if ( !vals.empty() ) {
				out << "\trepeat_delay: " << vals[0] << "\n";
			}
			continue;
		}

		const std::string primType = MapPrimType( low );
		if ( primType.empty() ) {
			if ( lex.PeekNextChar() == '{' ) {
				std::string brace;
				int bl = 0;
				lex.NextToken( brace, bl );
				SkipBraceBlock( lex );
			}
			continue;
		}

		std::string openBrace;
		int braceLine = tokLine;
		if ( !lex.NextToken( openBrace, braceLine ) || openBrace != "{" ) {
			outError = std::string( sourceName ) + ":" + std::to_string( braceLine ) + ": expected '{' after " + tok;
			return false;
		}

		out << "\tprim_" << primIndex++ << " {\n";
		out << "\t\ttype: " << primType << "\n";

		std::vector<std::string> allFlags;
		std::vector<std::string> allSpawnFlags;

		while ( lex.NextToken( tok, tokLine ) ) {
			if ( tok == "}" ) {
				break;
			}
			const std::string key = ToLower( tok );

			if ( key == "size" || key == "width" || key == "size2" || key == "width2" ||
				 key == "length" || key == "height" || key == "alpha" || key == "rgb" )
			{
				if ( lex.PeekNextChar() == '{' ) {
					std::string dstBlock = key;
					if ( key == "width" ) dstBlock = "size";
					else if ( key == "width2" ) dstBlock = "size2";
					else if ( key == "height" ) dstBlock = "length";
					if ( !EmitCurveBlock( lex, dstBlock, key == "rgb", out, sourceName, outError ) ) {
						return false;
					}
					continue;
				}
			}

			// Safely skip any unrecognised nested { ... } block so its closing '}'
			// never terminates the parent primitive prematurely.
			if ( lex.PeekNextChar() == '{' ) {
				std::string brace;
				int bl = 0;
				lex.NextToken( brace, bl );
				SkipBraceBlock( lex );
				continue;
			}

			if ( key == "shader" || key == "shaders" ||
				 key == "model" || key == "models" ||
				 key == "sound" || key == "sounds" ||
				 key == "impactfx" || key == "deathfx" ||
				 key == "emitfx" || key == "playfx" )
			{
				std::vector<std::string> list;
				if ( lex.PeekNextChar() == '[' ) {
					if ( !ReadBracketList( lex, list ) ) {
						outError = std::string( sourceName ) + ":" + std::to_string( tokLine ) + ": unterminated '[' list for " + key;
						return false;
					}
				} else {
					lex.ReadLineTokens( list );
					for ( std::string &s : list ) s = SanitizePathValue( s );
				}
				if ( !list.empty() ) {
					std::string dstKey = "materials";
					if ( key == "model" || key == "models" ) dstKey = "models";
					else if ( key == "sound" || key == "sounds" ) dstKey = "sounds";
					else if ( key == "impactfx" ) dstKey = "impact_fx";
					else if ( key == "deathfx" ) dstKey = "death_fx";
					else if ( key == "emitfx" ) dstKey = "emit_fx";
					else if ( key == "playfx" ) dstKey = "play_fx";

					out << "\t\t" << dstKey << ": ";
					for ( size_t i = 0; i < list.size(); ++i ) {
						if ( i > 0 ) out << ", ";
						out << list[i];
					}
					out << "\n";
				}
				continue;
			}

			std::vector<std::string> vals;
			lex.ReadLineTokens( vals );
			if ( vals.empty() ) {
				continue;
			}

			if ( key == "flags" || key == "flag" ) {
				for ( const std::string &v : vals ) {
					const std::string m = MapPrimFlag( ToLower( v ) );
					if ( !m.empty() ) allFlags.push_back( m );
				}
			} else if ( key == "spawnflags" || key == "spawnflag" ) {
				for ( const std::string &v : vals ) {
					const std::string m = MapSpawnFlag( ToLower( v ) );
					if ( !m.empty() ) allSpawnFlags.push_back( m );
				}
			} else if ( key == "name" ) {
				out << "\t\tname: " << vals[0] << "\n";
			} else if ( key == "count" ) {
				out << "\t\tcount: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "delay" ) {
				out << "\t\tdelay: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "life" ) {
				out << "\t\tlife: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "cullrange" ) {
				out << "\t\tcull_range: " << vals[0] << "\n";
			} else if ( key == "origin" ) {
				out << "\t\torigin: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "origin2" ) {
				out << "\t\torigin2: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "vel" || key == "velocity" ) {
				out << "\t\tvelocity: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "accel" || key == "acceleration" ) {
				out << "\t\taccel: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "wind" ) {
				out << "\t\twind: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "angle" || key == "angles" ) {
				out << "\t\tangle: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "angledelta" ) {
				out << "\t\tangle_delta: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "min" ) {
				out << "\t\tmin: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "max" ) {
				out << "\t\tmax: " << FormatRangeVec3( vals ) << "\n";
			} else if ( key == "gravity" ) {
				out << "\t\tgravity: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "bounce" || key == "elasticity" ) {
				out << "\t\tbounce: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "density" ) {
				out << "\t\tdensity: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "variance" ) {
				out << "\t\tvariance: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "chaos" ) {
				out << "\t\tchaos: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "rotation" ) {
				out << "\t\trotation: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "rotationdelta" ) {
				out << "\t\trotation_delta: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "stscale" ) {
				out << "\t\tst_scale: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "radius" ) {
				out << "\t\tradius: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "height" ) {
				out << "\t\theight: " << FormatRangeScalars( vals ) << "\n";
			} else if ( key == "intensity" ) {
				out << "\t\tintensity: " << FormatRangeScalars( vals ) << "\n";
			}
		}

		if ( !allFlags.empty() ) {
			out << "\t\tflags: ";
			for ( size_t i = 0; i < allFlags.size(); ++i ) {
				if ( i > 0 ) out << ", ";
				out << allFlags[i];
			}
			out << "\n";
		}
		if ( !allSpawnFlags.empty() ) {
			out << "\t\tspawn_flags: ";
			for ( size_t i = 0; i < allSpawnFlags.size(); ++i ) {
				if ( i > 0 ) out << ", ";
				out << allSpawnFlags[i];
			}
			out << "\n";
		}
		out << "\t}\n";
	}

	out << "}\n";
	outDfscript = out.str();

	// Validate generated .dfscript immediately through dfscript::Parse.
	dfscript::File checkFile;
	if ( !dfscript::Parse( outDfscript.data(), outDfscript.size(), std::string( sourceName ) + ".dfscript", checkFile, outError ) ) {
		return false;
	}
	return true;
}

} // namespace df3migrate
