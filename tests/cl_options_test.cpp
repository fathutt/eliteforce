/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "client/client.h"
#include "client/cl_options.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

clientStatic_t cls = {};

struct FakeCvar {
	std::string value;
	int flags = CVAR_ARCHIVE;
};

static std::map<std::string, FakeCvar> g_cvars;

static void SetFakeCvar( const char *name, const char *val, int flags = CVAR_ARCHIVE ) {
	g_cvars[name] = { val, flags };
}

int Cvar_Flags( const char *var_name ) {
	auto it = g_cvars.find( var_name );
	if ( it == g_cvars.end() ) {
		return CVAR_NONEXISTENT;
	}
	return it->second.flags;
}

char *Cvar_VariableString( const char *var_name ) {
	static char empty[] = "";
	auto it = g_cvars.find( var_name );
	if ( it == g_cvars.end() ) {
		return empty;
	}
	return it->second.value.data();
}

int Cvar_VariableIntegerValue( const char *var_name ) {
	return std::atoi( Cvar_VariableString( var_name ) );
}

void Cvar_Set( const char *var_name, const char *value ) {
	g_cvars[var_name].value = value ? value : "";
}

int SE_GetNumLanguages( void ) { return 1; }
const char *SE_GetLanguageName( int /*i*/ ) { return "english"; }
qboolean SE_HasString( const char * /*key*/ ) { return qfalse; }
const char *SE_GetString( const char * /*key*/ ) { return ""; }

static const int kFakeModes[][2] = {
	{ 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 },
	{ 3200, 1800 }, { 3840, 2160 }, { 1280, 800 }, { 1680, 1050 },
	{ 1920, 1200 }, { 2560, 1600 }, { 2560, 1080 }, { 3440, 1440 },
	{ 5120, 2160 }, { 3840, 1080 }, { 5120, 1440 }, { 7680, 2160 },
	{ 3840, 1200 }
};

int WIN_ModeCount( void ) { return (int)( sizeof( kFakeModes ) / sizeof( kFakeModes[0] ) ); }

qboolean WIN_ModeSize( int mode, int *width, int *height ) {
	if ( mode < 0 || mode >= WIN_ModeCount() ) {
		return qfalse;
	}
	if ( width ) *width = kFakeModes[mode][0];
	if ( height ) *height = kFakeModes[mode][1];
	return qtrue;
}

void Com_Printf( const char * /*fmt*/, ... ) {}

int Com_sprintf( char *dest, int size, const char *fmt, ... ) {
	va_list ap;
	va_start( ap, fmt );
	int n = std::vsnprintf( dest, (size_t)size, fmt, ap );
	va_end( ap );
	return n;
}

void Q_strncpyz( char *dest, const char *src, int destsize ) {
	if ( destsize <= 0 ) return;
	int i = 0;
	for ( ; i < destsize - 1 && src && src[i]; ++i ) {
		dest[i] = src[i];
	}
	dest[i] = '\0';
}

void Q_strcat( char *dest, int size, const char *src ) {
	int len = (int)std::strlen( dest );
	if ( len >= size - 1 ) return;
	Q_strncpyz( dest + len, src, size - len );
}

int Q_stricmp( const char *s1, const char *s2 ) {
	while ( *s1 && *s2 ) {
		char a = ( *s1 >= 'A' && *s1 <= 'Z' ) ? (char)( *s1 + 32 ) : *s1;
		char b = ( *s2 >= 'A' && *s2 <= 'Z' ) ? (char)( *s2 + 32 ) : *s2;
		if ( a != b ) return (unsigned char)a - (unsigned char)b;
		++s1;
		++s2;
	}
	return (unsigned char)*s1 - (unsigned char)*s2;
}

char *Q_strupr( char *s ) {
	for ( char *p = s; *p; ++p ) {
		if ( *p >= 'a' && *p <= 'z' ) *p = (char)( *p - 32 );
	}
	return s;
}

float Q_atof( const char *str ) {
	if ( !str || !str[0] ) return 0.0f;
	char *end = nullptr;
	const float v = std::strtof( str, &end );
	return ( end != str ) ? v : 0.0f;
}

char *va( const char *format, ... ) {
	static char buf[4][1024];
	static int idx = 0;
	char *out = buf[idx++ & 3];
	va_list ap;
	va_start( ap, format );
	std::vsnprintf( out, 1024, format, ap );
	va_end( ap );
	return out;
}

static const uiOption_t *FindOpt( const char *cvar ) {
	const int n = UI_OptionCount( UI_SET_SETTINGS );
	for ( int i = 0; i < n; ++i ) {
		const uiOption_t *opt = UI_OptionAt( UI_SET_SETTINGS, i );
		if ( opt && std::strcmp( opt->cvar, cvar ) == 0 ) {
			return opt;
		}
	}
	return nullptr;
}

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !(cond) ) { \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

int main() {
	// 1. Numeric-tolerant matching ("1.0" vs "1", "0.50" vs "0.5")
	CHECK( UI_OptionValueMatches( "1", "1.0" ) == qtrue );
	CHECK( UI_OptionValueMatches( "1.0", "1" ) == qtrue );
	CHECK( UI_OptionValueMatches( "0.5", "0.50" ) == qtrue );
	CHECK( UI_OptionValueMatches( "0.5", "0.6" ) == qfalse );
	CHECK( UI_OptionValueMatches( "red", "red" ) == qtrue );
	CHECK( UI_OptionValueMatches( "red", "blue" ) == qfalse );

	// 2. Basic player settings present and control kinds derived cleanly
	const uiOption_t *optMode = FindOpt( "r_mode" );
	const uiOption_t *optFull = FindOpt( "r_fullscreen" );
	const uiOption_t *optGamma = FindOpt( "r_gamma" );
	const uiOption_t *optVol = FindOpt( "s_volume" );
	const uiOption_t *optMusic = FindOpt( "s_musicvolume" );
	const uiOption_t *optVoice = FindOpt( "s_volumeVoice" );
	const uiOption_t *optSens = FindOpt( "sensitivity" );
	const uiOption_t *optSub = FindOpt( "g_subtitles" );
	const uiOption_t *optSkill = FindOpt( "g_spskill" );
	const uiOption_t *optCube = FindOpt( "r_cubeMapping" );
	const uiOption_t *optFovEarly = FindOpt( "cg_fov" );

	CHECK( optMode && optFull && optGamma && optVol && optMusic && optVoice );
	CHECK( optSens && optSub && optSkill && optCube && optFovEarly );
	CHECK( FindOpt( "g_saber_color" ) == nullptr );
	CHECK( FindOpt( "g_saberRealisticCombat" ) == nullptr );
	CHECK( FindOpt( "r_subdivisions" ) == nullptr );
	CHECK( FindOpt( "r_nocurves" ) == nullptr );
	CHECK( FindOpt( "m_pitch" ) == nullptr );

	CHECK( UI_OptionControl( optMode ) == UI_CONTROL_LIST );
	CHECK( UI_OptionValueCount( optMode ) == 18 );
	CHECK( UI_OptionControl( optFull ) == UI_CONTROL_TOGGLE );
	CHECK( UI_OptionControl( optGamma ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionControl( optVol ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionControl( optMusic ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionControl( optVoice ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionControl( optSens ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionControl( optSub ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionControl( optSkill ) == UI_CONTROL_STEPPER );

	// 3. Float default strings match table entries ("1.0" voice, "1" gamma, "0.25" music)
	SetFakeCvar( "s_volumeVoice", "1.0" );
	CHECK( UI_OptionValueIndex( optVoice ) == 10 );
	CHECK( std::strcmp( UI_OptionValueLabel( optVoice ), "100%" ) == 0 );

	SetFakeCvar( "r_gamma", "1" );
	CHECK( UI_OptionValueIndex( optGamma ) == 5 );

	SetFakeCvar( "s_musicvolume", "0.25" );
	CHECK( UI_OptionValueIndex( optMusic ) == 3 );
	CHECK( std::strcmp( UI_OptionValueLabel( optMusic ), "25%" ) == 0 );

	// 4. <select> direct index set on r_mode
	SetFakeCvar( "r_mode", "-2" );
	CHECK( UI_OptionValueIndex( optMode ) == 0 );
	CHECK( std::strcmp( UI_OptionValueLabelAt( optMode, 0 ), "desktop" ) == 0 );
	CHECK( std::strcmp( UI_OptionValueLabelAt( optMode, 3 ), "1920x1080" ) == 0 );
	CHECK( UI_OptionSetIndex( optMode, 3 ) == qtrue );
	CHECK( std::strcmp( Cvar_VariableString( "r_mode" ), "2" ) == 0 );
	CHECK( UI_OptionSetIndex( optMode, 3 ) == qfalse ); // no-op when already selected

	// 5. Latched restart tracking (Apply button)
	UI_OptionClearRestart();
	CHECK( UI_OptionNeedsRestart() == qfalse );

	SetFakeCvar( "cg_fov", "80", CVAR_ARCHIVE );
	CHECK( optFovEarly->latched == qfalse );
	CHECK( UI_OptionStep( optFovEarly, 1 ) == qtrue );
	CHECK( UI_OptionNeedsRestart() == qfalse );

	SetFakeCvar( "r_fullscreen", "0", CVAR_ARCHIVE );
	UI_OptionCycle( optFull );
	CHECK( std::strcmp( Cvar_VariableString( "r_fullscreen" ), "1" ) == 0 );
	CHECK( UI_OptionNeedsRestart() == qfalse );

	SetFakeCvar( "r_cubeMapping", "0", CVAR_ARCHIVE | CVAR_LATCH );
	UI_OptionCycle( optCube );
	CHECK( UI_OptionNeedsRestart() == qtrue );
	UI_OptionClearRestart();
	CHECK( UI_OptionNeedsRestart() == qfalse );

	// 6. Clamping at list ends for difficulty (0..2 per NPC-04)
	SetFakeCvar( "g_spskill", "2" );
	CHECK( UI_OptionStep( optSkill, 1 ) == qfalse );
	CHECK( UI_OptionStep( optSkill, -1 ) == qtrue );
	CHECK( std::strcmp( Cvar_VariableString( "g_spskill" ), "1" ) == 0 );

	// 7. UI-05: cg_fov dynamic effective horizontal FOV
	const uiOption_t *optFov = FindOpt( "cg_fov" );
	CHECK( optFov != nullptr );
	CHECK( UI_OptionControl( optFov ) == UI_CONTROL_STEPPER );

	CHECK( (int)std::lround( UI_CalcEffectiveFov( 80.0f, 1024, 768, qtrue ) ) == 80 );
	CHECK( (int)std::lround( UI_CalcEffectiveFov( 80.0f, 1920, 1080, qtrue ) ) == 96 );
	CHECK( (int)std::lround( UI_CalcEffectiveFov( 80.0f, 1920, 1080, qfalse ) ) == 80 );
	CHECK( (int)std::lround( UI_CalcEffectiveFov( 80.0f, 3440, 1440, qtrue ) ) == 113 );

	SetFakeCvar( "cg_fov", "80" );
	SetFakeCvar( "cg_fovAspectAdjust", "1" );
	cls.glconfig.vidWidth = 1920;
	cls.glconfig.vidHeight = 1080;
	CHECK( std::strcmp( UI_OptionValueLabel( optFov ), "80 (96 deg)" ) == 0 );
	cls.glconfig.vidWidth = 1024;
	cls.glconfig.vidHeight = 768;
	CHECK( std::strcmp( UI_OptionValueLabel( optFov ), "80" ) == 0 );
	cls.glconfig.vidWidth = 1920;
	cls.glconfig.vidHeight = 1080;
	SetFakeCvar( "cg_fovAspectAdjust", "0" );
	CHECK( std::strcmp( UI_OptionValueLabel( optFov ), "80" ) == 0 );

	// 8. PRF-04: spatial upscaler controls (r_upscale, r_upscaleScale, r_fsrSharpness)
	const uiOption_t *optUpscale = FindOpt( "r_upscale" );
	const uiOption_t *optUpscaleScale = FindOpt( "r_upscaleScale" );
	const uiOption_t *optFsrSharp = FindOpt( "r_fsrSharpness" );
	CHECK( optUpscale != nullptr && optUpscaleScale != nullptr && optFsrSharp != nullptr );
	CHECK( UI_OptionControl( optUpscale ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionControl( optUpscaleScale ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionControl( optFsrSharp ) == UI_CONTROL_STEPPER );
	CHECK( optUpscale->latched == qfalse && optUpscaleScale->latched == qfalse && optFsrSharp->latched == qfalse );

	UI_OptionClearRestart();
	SetFakeCvar( "r_upscale", "0" );
	SetFakeCvar( "r_upscaleScale", "1.0" );
	SetFakeCvar( "r_fsrSharpness", "0.2" );
	CHECK( std::strcmp( UI_OptionValueLabel( optUpscale ), "off" ) == 0 );
	CHECK( std::strcmp( UI_OptionValueLabel( optUpscaleScale ), "100%" ) == 0 );
	CHECK( std::strcmp( UI_OptionValueLabel( optFsrSharp ), "high" ) == 0 );
	CHECK( UI_OptionStep( optUpscale, 1 ) == qtrue );
	CHECK( std::strcmp( UI_OptionValueLabel( optUpscale ), "lanczos" ) == 0 );
	CHECK( UI_OptionStep( optUpscale, 1 ) == qtrue );
	CHECK( std::strcmp( UI_OptionValueLabel( optUpscale ), "fsr" ) == 0 );
	CHECK( UI_OptionStep( optUpscale, 1 ) == qfalse );
	CHECK( UI_OptionNeedsRestart() == qfalse );

	// 9. P4-1: default retro texture filter mode (GL_NEAREST_MIPMAP_NEAREST -> "retro")
	const uiOption_t *optTexMode = FindOpt( "r_textureMode" );
	CHECK( optTexMode != nullptr );
	SetFakeCvar( "r_textureMode", "GL_NEAREST_MIPMAP_NEAREST" );
	CHECK( UI_OptionValueIndex( optTexMode ) == 0 );
	CHECK( std::strcmp( UI_OptionValueLabel( optTexMode ), "retro" ) == 0 );
	CHECK( UI_OptionValueCount( optTexMode ) == 4 );

	// 10. P4-2: 35mm film finish mode (r_filmFinish: 0=off, 1=subtle, 2=cinema)
	const uiOption_t *optFilm = FindOpt( "r_filmFinish" );
	CHECK( optFilm != nullptr );
	SetFakeCvar( "r_filmFinish", "1" );
	CHECK( UI_OptionControl( optFilm ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionValueCount( optFilm ) == 3 );
	CHECK( std::strcmp( UI_OptionValueLabel( optFilm ), "subtle" ) == 0 );
	CHECK( UI_OptionStep( optFilm, 1 ) == qtrue );
	CHECK( std::strcmp( UI_OptionValueLabel( optFilm ), "cinema" ) == 0 );
	CHECK( UI_OptionStep( optFilm, 1 ) == qfalse );
	CHECK( UI_OptionStep( optFilm, -1 ) == qtrue );
	CHECK( UI_OptionStep( optFilm, -1 ) == qtrue );
	CHECK( std::strcmp( UI_OptionValueLabel( optFilm ), "off" ) == 0 );

	// 11. P5-6 (ENG-40): separate third-person FOV setting (58=narrow, 63=default, 70=wide)
	const uiOption_t *optTpsFov = FindOpt( "cg_thirdPersonFov" );
	CHECK( optTpsFov != nullptr );
	CHECK( std::strcmp( optTpsFov->group, "Display" ) == 0 );
	SetFakeCvar( "cg_thirdPersonFov", "63" );
	CHECK( UI_OptionControl( optTpsFov ) == UI_CONTROL_STEPPER );
	CHECK( UI_OptionValueCount( optTpsFov ) == 3 );
	CHECK( std::strcmp( UI_OptionValueLabel( optTpsFov ), "default" ) == 0 );
	CHECK( UI_OptionStep( optTpsFov, 1 ) == qtrue );
	CHECK( std::strcmp( UI_OptionValueLabel( optTpsFov ), "wide" ) == 0 );
	CHECK( UI_OptionStep( optTpsFov, -1 ) == qtrue );
	CHECK( UI_OptionStep( optTpsFov, -1 ) == qtrue );
	CHECK( std::strcmp( UI_OptionValueLabel( optTpsFov ), "narrow" ) == 0 );

	if ( g_failures == 0 ) {
		std::printf( "cl_options_test: OK\n" );
		return 0;
	}
	return 1;
}
