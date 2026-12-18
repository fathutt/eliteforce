/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "asset/cin_timeline.h"
#include "core/dfscript.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <vector>

namespace df3::cin
{

namespace
{

bool ReadTextValue( const dfscript::Node &node, std::string &out, std::string &err )
{
	if ( node.bBlock || node.items.empty() ) {
		err = node.Where() + ": `" + node.name + "` must be a text value";
		return false;
	}
	std::string joined;
	for ( size_t i = 0; i < node.items.size(); ++i ) {
		if ( node.items[i].bVector ) {
			err = node.Where() + ": `" + node.name + "` cannot be a vector";
			return false;
		}
		if ( i > 0 ) {
			joined += ", ";
		}
		joined += node.items[i].text;
	}
	if ( joined.size() >= 2 && joined.front() == '"' && joined.back() == '"' ) {
		joined = joined.substr( 1, joined.size() - 2 );
	}
	out = std::move( joined );
	return true;
}

bool StrEqualsIgnoreCase( const std::string &a, const char *b )
{
	if ( !b ) {
		return false;
	}
	size_t i = 0;
	for ( ; i < a.size() && b[i] != '\0'; ++i ) {
		if ( std::tolower( static_cast<unsigned char>( a[i] ) ) !=
		     std::tolower( static_cast<unsigned char>( b[i] ) ) ) {
			return false;
		}
	}
	return i == a.size() && b[i] == '\0';
}

std::string ToLowerAscii( const std::string &s )
{
	std::string out = s;
	for ( char &c : out ) {
		c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
	}
	return out;
}

bool HasExtension( const std::string &path )
{
	const size_t slash = path.find_last_of( "/\\" );
	const size_t dot = path.find_last_of( '.' );
	return dot != std::string::npos && ( slash == std::string::npos || dot > slash );
}

std::string ProbeWithExtensions( const std::string &base,
                                 const std::function<bool( const char * )> &existsFn )
{
	if ( base.empty() ) {
		return {};
	}
	if ( HasExtension( base ) ) {
		return existsFn( base.c_str() ) ? base : std::string{};
	}
	const std::string ogg = base + ".ogg";
	if ( existsFn( ogg.c_str() ) ) {
		return ogg;
	}
	const std::string wav = base + ".wav";
	if ( existsFn( wav.c_str() ) ) {
		return wav;
	}
	return {};
}

bool ParseChannel( const std::string &word, CueChannel &out )
{
	if ( StrEqualsIgnoreCase( word, "auto" ) ) {
		out = CueChannel::Auto;
		return true;
	}
	if ( StrEqualsIgnoreCase( word, "voice" ) ) {
		out = CueChannel::Voice;
		return true;
	}
	if ( StrEqualsIgnoreCase( word, "sfx" ) ) {
		out = CueChannel::Sfx;
		return true;
	}
	return false;
}

} // namespace

bool ParseTimeline( const char *text, const char *path, Timeline &out, std::string &err )
{
	out = Timeline{};
	err.clear();

	if ( !text ) {
		err = std::string( path ? path : "<memory>" ) + ": null timeline text";
		return false;
	}

	dfscript::File file;
	if ( !dfscript::Parse( text, std::strlen( text ), path ? path : "<memory>", file, err ) ) {
		return false;
	}

	if ( file.version != 1 ) {
		err = std::string( path ? path : "<memory>" ) + ": expected @version 1";
		return false;
	}
	if ( file.kind != dfscript::Kind::Data ) {
		err = std::string( path ? path : "<memory>" ) + ": expected @kind data";
		return false;
	}

	const std::vector<std::string> kAudioKeys = { "music", "sfx", "voice" };
	const std::vector<std::string> kCueKeys   = {
		"at_ms", "sound", "channel", "speaker", "text", "duration_ms"
	};

	const dfscript::Node *audioNode = nullptr;
	const dfscript::Node *cuesNode  = nullptr;
	for ( const dfscript::Node &sec : file.sections ) {
		if ( sec.name == "audio" ) {
			audioNode = &sec;
		} else if ( sec.name == "cues" ) {
			cuesNode = &sec;
		} else {
			err = sec.Where() + ": unknown top-level section `" + sec.name + "` (expected `audio` or `cues`)";
			return false;
		}
	}

	if ( audioNode ) {
		if ( !audioNode->bBlock ) {
			err = audioNode->Where() + ": `audio` must be a block";
			return false;
		}
		if ( !dfscript::CheckKeys( *audioNode, kAudioKeys, err ) ) {
			return false;
		}
		if ( const dfscript::Node *p = audioNode->Kid( "music" ) ) {
			if ( !dfscript::Word( *p, out.audio.music, err ) ) {
				return false;
			}
		}
		if ( const dfscript::Node *p = audioNode->Kid( "sfx" ) ) {
			if ( !dfscript::Word( *p, out.audio.sfx, err ) ) {
				return false;
			}
		}
		if ( const dfscript::Node *p = audioNode->Kid( "voice" ) ) {
			if ( !dfscript::Word( *p, out.audio.voice, err ) ) {
				return false;
			}
		}
	}

	if ( cuesNode ) {
		if ( !cuesNode->bBlock ) {
			err = cuesNode->Where() + ": `cues` must be a block";
			return false;
		}
		out.cues.reserve( cuesNode->kids.size() );
		for ( const dfscript::Node &cNode : cuesNode->kids ) {
			if ( !cNode.bBlock ) {
				err = cNode.Where() + ": `" + cNode.name + "` inside `cues` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( cNode, kCueKeys, err ) ) {
				return false;
			}

			Cue cue{};
			cue.id = cNode.name;

			const dfscript::Node *atNode = cNode.Kid( "at_ms" );
			if ( !atNode ) {
				err = cNode.Where() + ": cue `" + cNode.name + "` is missing required `at_ms`";
				return false;
			}
			int atVal = 0;
			if ( !dfscript::Int( *atNode, atVal, err ) || atVal < 0 ) {
				if ( err.empty() ) {
					err = atNode->Where() + ": `at_ms` must be >= 0";
				}
				return false;
			}
			cue.atMs = static_cast<int64_t>( atVal );

			if ( const dfscript::Node *p = cNode.Kid( "sound" ) ) {
				if ( !dfscript::Word( *p, cue.sound, err ) ) {
					return false;
				}
			}
			if ( const dfscript::Node *p = cNode.Kid( "channel" ) ) {
				std::string chWord;
				if ( !dfscript::Word( *p, chWord, err ) ) {
					return false;
				}
				if ( !ParseChannel( chWord, cue.channel ) ) {
					err = p->Where() + ": unknown cue channel `" + chWord + "` (expected auto, voice, or sfx)";
					return false;
				}
			}
			if ( const dfscript::Node *p = cNode.Kid( "speaker" ) ) {
				if ( !ReadTextValue( *p, cue.speaker, err ) ) {
					return false;
				}
			}
			if ( const dfscript::Node *p = cNode.Kid( "text" ) ) {
				if ( !ReadTextValue( *p, cue.text, err ) ) {
					return false;
				}
			}
			if ( const dfscript::Node *p = cNode.Kid( "duration_ms" ) ) {
				int durVal = 0;
				if ( !dfscript::Int( *p, durVal, err ) || durVal < 0 ) {
					if ( err.empty() ) {
						err = p->Where() + ": `duration_ms` must be >= 0";
					}
					return false;
				}
				cue.durationMs = static_cast<int64_t>( durVal );
			} else if ( !cue.text.empty() ) {
				cue.durationMs = kDefaultSubtitleDurationMs;
			}

			if ( cue.sound.empty() && cue.text.empty() ) {
				err = cNode.Where() + ": cue `" + cNode.name + "` must specify `sound` and/or `text`";
				return false;
			}

			out.cues.push_back( std::move( cue ) );
		}

		std::stable_sort( out.cues.begin(), out.cues.end(),
			[]( const Cue &a, const Cue &b ) { return a.atMs < b.atMs; } );
	}

	return true;
}

std::string ResolveStemPath( const std::string &rawPath,
                             const std::string &language,
                             bool tryLocalized,
                             const std::function<bool( const char * )> &existsFn )
{
	if ( rawPath.empty() || !existsFn ) {
		return {};
	}

	std::string clean = rawPath;
	for ( char &c : clean ) {
		if ( c == '\\' ) {
			c = '/';
		}
	}

	if ( tryLocalized && !language.empty() && !StrEqualsIgnoreCase( language, "english" ) ) {
		const std::string lang = ToLowerAscii( language );
		// 1) Suffix style: <stem>_<lang>.ogg (e.g. sound/video/ja01_voice_russian.ogg)
		std::string baseNoExt = clean;
		if ( HasExtension( baseNoExt ) ) {
			baseNoExt.erase( baseNoExt.find_last_of( '.' ) );
		}
		const std::string suffixed = ProbeWithExtensions( baseNoExt + "_" + lang, existsFn );
		if ( !suffixed.empty() ) {
			return suffixed;
		}
		// 2) Directory style: sound/<lang>/<rest> when path starts with sound/
		if ( clean.size() > 6 && ToLowerAscii( clean.substr( 0, 6 ) ) == "sound/" ) {
			const std::string dirStyle = ProbeWithExtensions( "sound/" + lang + "/" + clean.substr( 6 ), existsFn );
			if ( !dirStyle.empty() ) {
				return dirStyle;
			}
		}
	}

	const std::string direct = ProbeWithExtensions( clean, existsFn );
	if ( !direct.empty() ) {
		return direct;
	}
	return {};
}

void TimelineRunner::Load( Timeline tl )
{
	timeline_ = std::move( tl );
	soundFired_.assign( timeline_.cues.size(), false );
	activeSubIndex_ = -1;
	loaded_ = true;
}

void TimelineRunner::Clear()
{
	timeline_ = Timeline{};
	soundFired_.clear();
	activeSubIndex_ = -1;
	loaded_ = false;
}

void TimelineRunner::Reset()
{
	std::fill( soundFired_.begin(), soundFired_.end(), false );
	activeSubIndex_ = -1;
}

void TimelineRunner::Advance( int64_t movieTimeUs,
                              const SoundCallback &onSound,
                              const SubtitleCallback &onSubtitle )
{
	if ( !loaded_ || timeline_.cues.empty() ) {
		return;
	}

	int bestSub = -1;
	for ( size_t i = 0; i < timeline_.cues.size(); ++i ) {
		const Cue &cue = timeline_.cues[i];
		const int64_t startUs = cue.atMs * 1000LL;
		if ( movieTimeUs < startUs ) {
			break; // cues are sorted by atMs ascending
		}

		if ( !cue.sound.empty() && !soundFired_[i] ) {
			soundFired_[i] = true;
			if ( onSound ) {
				onSound( cue );
			}
		}

		if ( !cue.text.empty() && cue.durationMs > 0 ) {
			const int64_t endUs = ( cue.atMs + cue.durationMs ) * 1000LL;
			if ( movieTimeUs < endUs ) {
				bestSub = static_cast<int>( i );
			}
		}
	}

	if ( bestSub != activeSubIndex_ ) {
		activeSubIndex_ = bestSub;
		if ( onSubtitle ) {
			if ( bestSub >= 0 ) {
				const Cue &c = timeline_.cues[static_cast<size_t>( bestSub )];
				onSubtitle( c.speaker, c.text );
			} else {
				onSubtitle( std::string{}, std::string{} );
			}
		}
	}
}

} // namespace df3::cin
