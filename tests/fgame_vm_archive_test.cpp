/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-08: Red-to-green acceptance tests for Morpheus VM, Event pool, and Archiver hardening.

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#if !defined(_WIN32)
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "_pch_cpp.h"
#include "archive.h"
#include "class.h"
#include "compiler.h"
#include "sim_main.h"
#include "gamecvars.h"
#include "interpreter.h"
#include "level.h"
#include "listener.h"
#include "program.h"

namespace {

int gFailures = 0;

struct VmRejectedError {};
bool gThrowOnError = false;
int gGiErrorCount = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

struct MemFileEntry {
	std::vector<uint8_t> data;
	size_t cursor = 0;
};

struct MemVfsState {
	std::unordered_map<std::string, std::vector<uint8_t>> files;
	std::unordered_map<fileHandle_t, std::pair<std::string, MemFileEntry>> openWrites;
	fileHandle_t nextHandle = 1;
	std::unordered_map<std::string, cvar_t> cvars;
};

MemVfsState gMemVfs;

void *StubMalloc( int size ) {
	return std::malloc( size > 0 ? static_cast<size_t>( size ) : 1u );
}

void StubFree( void *ptr ) {
	std::free( ptr );
}

void StubPrintf( const char * /*fmt*/, ... ) {}

void StubError( int /*level*/, const char *fmt, ... ) {
	va_list ap;
	char buf[ 1024 ];
	va_start( ap, fmt );
	std::vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	++gGiErrorCount;
	if ( gThrowOnError ) {
		throw VmRejectedError{};
	}
}

cvar_t *StubCvar( const char *name, const char *value, int /*flags*/ ) {
	const std::string key = name ? name : "";
	auto &cv = gMemVfs.cvars[ key ];
	if ( value ) {
		cv.integer = std::atoi( value );
		cv.value = std::strtof( value, nullptr );
	}
	return &cv;
}

fileHandle_t StubFSOpenWrite( const char *qpath ) {
	if ( !qpath ) {
		return 0;
	}
	const fileHandle_t h = gMemVfs.nextHandle++;
	gMemVfs.openWrites[ h ] = { qpath, MemFileEntry{} };
	return h;
}

int StubFSWrite( const void *buffer, int len, fileHandle_t f ) {
	auto it = gMemVfs.openWrites.find( f );
	if ( it == gMemVfs.openWrites.end() || len < 0 ) {
		return 0;
	}
	MemFileEntry &entry = it->second.second;
	const size_t ulen = static_cast<size_t>( len );
	if ( entry.cursor + ulen > entry.data.size() ) {
		entry.data.resize( entry.cursor + ulen );
	}
	if ( ulen > 0 ) {
		std::memcpy( entry.data.data() + entry.cursor, buffer, ulen );
		entry.cursor += ulen;
	}
	return len;
}

int StubFSTell( fileHandle_t f ) {
	auto it = gMemVfs.openWrites.find( f );
	if ( it == gMemVfs.openWrites.end() ) {
		return 0;
	}
	return static_cast<int>( it->second.second.cursor );
}

int StubFSSeek( fileHandle_t f, long offset, int origin ) {
	auto it = gMemVfs.openWrites.find( f );
	if ( it == gMemVfs.openWrites.end() ) {
		return -1;
	}
	MemFileEntry &entry = it->second.second;
	long base = 0;
	if ( origin == FS_SEEK_CUR ) {
		base = static_cast<long>( entry.cursor );
	} else if ( origin == FS_SEEK_END ) {
		base = static_cast<long>( entry.data.size() );
	}
	const long target = base + offset;
	if ( target < 0 ) {
		return -1;
	}
	entry.cursor = static_cast<size_t>( target );
	if ( entry.cursor > entry.data.size() ) {
		entry.data.resize( entry.cursor, 0 );
	}
	return 0;
}

void StubFSClose( fileHandle_t f ) {
	auto it = gMemVfs.openWrites.find( f );
	if ( it == gMemVfs.openWrites.end() ) {
		return;
	}
	gMemVfs.files[ it->second.first ] = std::move( it->second.second.data );
	gMemVfs.openWrites.erase( it );
}

int StubFSReadFile( const char *name, void **buf, qboolean /*quiet*/ ) {
	if ( !name || !buf ) {
		return -1;
	}
	auto it = gMemVfs.files.find( name );
	if ( it == gMemVfs.files.end() ) {
		*buf = nullptr;
		return -1;
	}
	const size_t sz = it->second.size();
	void *copy = std::malloc( sz > 0 ? sz : 1u );
	if ( sz > 0 ) {
		std::memcpy( copy, it->second.data(), sz );
	}
	*buf = copy;
	return static_cast<int>( sz );
}

void StubFSFreeFile( void *buf ) {
	std::free( buf );
}

void StubSetConfigstring( int /*index*/, const char * /*val*/ ) {}

void StubLoadLevelStrings( const char * /*levelName*/ ) {}

void StubGetLevelDefs( const char * /*name*/,
	const char **environmentName,
	const char **levelName,
	const char **sublevelName ) {
	if ( environmentName ) {
		*environmentName = "";
	}
	if ( levelName ) {
		*levelName = "";
	}
	if ( sublevelName ) {
		*sublevelName = "";
	}
}

void InitGameImportStubs() {
	gMemVfs.files.clear();
	gMemVfs.openWrites.clear();
	gMemVfs.cvars.clear();
	gMemVfs.nextHandle = 1;

	gi.Malloc = StubMalloc;
	gi.Free = StubFree;
	gi.Printf = StubPrintf;
	gi.DPrintf = StubPrintf;
	gi.WPrintf = StubPrintf;
	gi.WDPrintf = StubPrintf;
	gi.DebugPrintf = StubPrintf;
	gi.Error = StubError;
	gi.cvar = StubCvar;
	gi.setConfigstring = StubSetConfigstring;
	gi.SR_LoadLevelStrings = StubLoadLevelStrings;
	gi.GetLevelDefs = StubGetLevelDefs;

	gi.FS_FOpenFileWrite = StubFSOpenWrite;
	gi.FS_Write = StubFSWrite;
	gi.FS_FTell = StubFSTell;
	gi.FS_FSeek = StubFSSeek;
	gi.FS_FCloseFile = StubFSClose;
	gi.FS_ReadFile = StubFSReadFile;
	gi.FS_FreeFile = StubFSFreeFile;

	scr_printfunccalls = StubCvar( "scr_printfunccalls", "0", 0 );
	scr_printeventcalls = StubCvar( "scr_printeventcalls", "0", 0 );
	sv_fps = StubCvar( "sv_fps", "20", 0 );
	dedicated = StubCvar( "dedicated", "0", 0 );
}

#if !defined(_WIN32)
template <typename Fn>
bool RunIsolatedChild( Fn &&fn, const char *label ) {
	std::fflush( nullptr );
	const pid_t pid = fork();
	if ( pid < 0 ) {
		std::fprintf( stderr, "FAIL: fork() failed for %s\n", label );
		return false;
	}
	if ( pid == 0 ) {
		const bool ok = fn();
		_exit( ok ? 0 : 1 );
	}
	int status = 0;
	if ( waitpid( pid, &status, 0 ) < 0 ) {
		std::fprintf( stderr, "FAIL: waitpid() failed for %s\n", label );
		return false;
	}
	if ( WIFSIGNALED( status ) ) {
		std::fprintf( stderr, "FAIL: %s crashed with signal %d\n", label, WTERMSIG( status ) );
		return false;
	}
	return WIFEXITED( status ) && WEXITSTATUS( status ) == 0;
}
#endif

void WriteVersionHeaderArchive( const char *path, int savegameVersion ) {
	Archiver arc;
	if ( !arc.Create( path, false ) ) {
		return;
	}
	int apiVersion = GAME_API_VERSION;
	int sgVersion = savegameVersion;
	arc.ArchiveInteger( &apiVersion );
	arc.ArchiveInteger( &sgVersion );
	arc.Close();
}

void TestSavegameVersionAndArchiveUseTypes() {
	WriteVersionHeaderArchive( "mem://ver8.arc", 8 );
	WriteVersionHeaderArchive( "mem://ver9.arc", 9 );
	WriteVersionHeaderArchive( "mem://ver10.arc", 10 );

	Check( G_LevelArchiveValid( "mem://ver8.arc" ) == 0,
		"G_LevelArchiveValid rejects legacy SAVEGAME_VERSION 8" );
	Check( G_LevelArchiveValid( "mem://ver9.arc" ) == 0,
		"G_LevelArchiveValid rejects legacy SAVEGAME_VERSION 9" );
	Check( G_LevelArchiveValid( "mem://ver10.arc" ) != 0,
		"G_LevelArchiveValid accepts SAVEGAME_VERSION 10" );

	{
		Archiver saveArc;
		Check( saveArc.Create( "mem://type_tag.arc", false ) != 0,
			"Archiver::Create succeeds for type-tag test" );
		int val = 12345678;
		saveArc.ArchiveInteger( &val );
		saveArc.Close();
	}

	{
		Archiver loadFloatArc;
		Check( loadFloatArc.Read( "mem://type_tag.arc", false ) != 0,
			"Archiver::Read opens type-tag archive" );
		float fval = 0.0f;
		loadFloatArc.ArchiveFloat( &fval );
		loadFloatArc.Close();
		Check( !loadFloatArc.NoErrors(),
			"ARCHIVE_USE_TYPES detects ArchiveInteger -> ArchiveFloat mismatch" );
	}

	{
		Archiver loadStrArc;
		Check( loadStrArc.Read( "mem://type_tag.arc", false ) != 0,
			"Archiver::Read opens type-tag archive for string mismatch" );
		str sval;
		loadStrArc.ArchiveString( &sval );
		loadStrArc.Close();
		Check( !loadStrArc.NoErrors(),
			"ARCHIVE_USE_TYPES detects ArchiveInteger -> ArchiveString mismatch" );
	}
}

void TestMalformedAndTruncatedArchives() {
	{
		Archiver saveArc;
		Check( saveArc.Create( "mem://trunc_str.arc", false ) != 0,
			"Archiver::Create succeeds for truncated string test" );
		str payload( "voyager_sensor_array_calibration" );
		saveArc.ArchiveString( &payload );
		saveArc.Close();

		auto &bytes = gMemVfs.files[ "mem://trunc_str.arc" ];
		if ( bytes.size() > 16 ) {
			bytes.resize( bytes.size() - 16 );
		}

		Archiver loadArc;
		if ( loadArc.Read( "mem://trunc_str.arc", false ) ) {
			str out;
			loadArc.ArchiveString( &out );
			loadArc.Close();
			Check( !loadArc.NoErrors(),
				"Archiver::ArchiveString rejects truncated string payload" );
		} else {
			Check( true, "Archiver::Read rejects truncated archive" );
		}
	}

	{
		Archiver saveArc;
		Check( saveArc.Create( "mem://oversized_str.arc", false ) != 0,
			"Archiver::Create succeeds for oversized string test" );
		str marker( "AAAA" );
		saveArc.ArchiveString( &marker );
		saveArc.Close();

		auto &bytes = gMemVfs.files[ "mem://oversized_str.arc" ];
		bool patched = false;
		const uint8_t tag[ 4 ] = { 'A', 'A', 'A', 'A' };
		for ( size_t i = 8; i + 4 <= bytes.size(); ++i ) {
			if ( std::memcmp( bytes.data() + i, tag, 4 ) == 0 ) {
				const uint8_t len4[ 4 ] = { 4, 0, 0, 0 };
				const uint8_t len8[ 8 ] = { 4, 0, 0, 0, 0, 0, 0, 0 };
				const uint8_t huge[ 4 ] = { 0xff, 0xff, 0xff, 0x3f }; // ~1 GB
				if ( std::memcmp( bytes.data() + i - 8, len8, 8 ) == 0 ) {
					std::memcpy( bytes.data() + i - 8, huge, 4 );
					patched = true;
				} else if ( std::memcmp( bytes.data() + i - 4, len4, 4 ) == 0 ) {
					std::memcpy( bytes.data() + i - 4, huge, 4 );
					patched = true;
				}
				break;
			}
		}
		Check( patched, "Test setup located string length prefix in archive" );

		auto runOversizedRead = []() -> bool {
			Archiver loadArc;
			if ( !loadArc.Read( "mem://oversized_str.arc", false ) ) {
				return true;
			}
			str out;
			loadArc.ArchiveString( &out );
			loadArc.Close();
			return !loadArc.NoErrors();
		};
#if !defined(_WIN32)
		Check( RunIsolatedChild( runOversizedRead, "oversized ArchiveString rejection" ),
			"Archiver::ArchiveString rejects corrupted gigabyte string length cleanly" );
#else
		Check( runOversizedRead(),
			"Archiver::ArchiveString rejects corrupted gigabyte string length cleanly" );
#endif
	}
}

void TestEventPoolAndNullDelete() {
	constexpr int kCount = 6500;
	std::vector<Event *> pool;
	pool.reserve( kCount );

	for ( int i = 0; i < kCount; ++i ) {
		Event *ev = new Event();
		if ( ev != nullptr ) {
			pool.push_back( ev );
		}
	}
	Check( static_cast<int>( pool.size() ) == kCount,
		"Event::operator new allocates > 6,500 simultaneous events cleanly" );

	std::sort( pool.begin(), pool.end() );
	const bool allDistinct = ( std::adjacent_find( pool.begin(), pool.end() ) == pool.end() );
	Check( allDistinct, "All 6,500 simultaneously allocated Event pointers are distinct" );

	for ( Event *ev : pool ) {
		delete ev;
	}

#if !defined(_WIN32)
	const bool nullDelOk = RunIsolatedChild(
		[]() -> bool {
			Event *nullEv = nullptr;
			delete nullEv;
			Event::operator delete( nullptr );
			return true;
		},
		"Event::operator delete(nullptr)" );
	Check( nullDelOk, "Event::operator delete(nullptr) does not crash" );
#else
	Event *nullEv = nullptr;
	delete nullEv;
	Event::operator delete( nullptr );
#endif
}

void TestTypeAndEventPointerArchive() {
	{
		def_t defObj;
		defObj.name = "game08_type_def";
		defObj._onDefList = false;
		defObj.type = nullptr;

		type_t srcType;
		srcType.type = ev_float;
		srcType.def = &defObj;
		srcType.aux_type = nullptr;
		srcType.num_parms = 0;
		srcType.min_parms = 0;

		Archiver saveArc;
		Check( saveArc.Create( "mem://type_arc.arc", false ) != 0,
			"Archiver::Create succeeds for type_t round-trip" );
		srcType.Archive( saveArc );
		saveArc.Close();
		Check( saveArc.NoErrors() != 0, "type_t save completes without error" );

		Archiver loadArc;
		Check( loadArc.Read( "mem://type_arc.arc", false ) != 0,
			"Archiver::Read opens type_t archive" );
		type_t restored;
		restored.Archive( loadArc );
		Check( restored.def != nullptr,
			"type_t::Archive populates restored.def immediately without redundant fixup clobber" );
		loadArc.Close();
		Check( loadArc.NoErrors() != 0 && restored.def != nullptr &&
			restored.def->name == "game08_type_def",
			"type_t::Archive round-trips def_t cleanly" );
		delete restored.def;
	}

	{
		Event *nullEv = nullptr;
		Event *srcEv = new Event();
		srcEv->AddInteger( 77 );

		Archiver saveArc;
		Check( saveArc.Create( "mem://evptr.arc", false ) != 0,
			"Archiver::Create succeeds for ArchiveEventPointer" );
		saveArc.ArchiveEventPointer( &nullEv );
		saveArc.ArchiveEventPointer( &srcEv );
		saveArc.Close();
		delete srcEv;

		Event *priorNullTarget = new Event();
		SafePtr<Event> watchNull( priorNullTarget );
		Event *priorValidTarget = new Event();
		SafePtr<Event> watchValid( priorValidTarget );

		Archiver loadArc;
		Check( loadArc.Read( "mem://evptr.arc", false ) != 0,
			"Archiver::Read opens ArchiveEventPointer archive" );
		loadArc.ArchiveEventPointer( &priorNullTarget );
		loadArc.ArchiveEventPointer( &priorValidTarget );
		loadArc.Close();

		Check( priorNullTarget == nullptr && watchNull.Pointer() == nullptr,
			"ArchiveEventPointer frees prior non-null Event when loading null" );
		Check( priorValidTarget != nullptr && watchValid.Pointer() == nullptr &&
			priorValidTarget->NumArgs() == 1 && priorValidTarget->GetInteger( 1 ) == 77,
			"ArchiveEventPointer frees prior Event and restores new Event" );
		delete priorValidTarget;
	}
}

void TestMorpheusVmBoundsChecks() {
	Program prog;
	prog.setInteger( 10, -42 );
	Check( prog.getInteger( 10 ) == -42,
		"Program::setInteger/getInteger round-trips valid register" );

	auto checkRejected = []( auto &&fn ) -> bool {
		gThrowOnError = true;
		bool rejected = false;
		try {
			fn();
		} catch ( const VmRejectedError & ) {
			rejected = true;
		} catch ( const char * ) {
			rejected = true;
		}
		gThrowOnError = false;
		return rejected;
	};

#if !defined(_WIN32)
	Check( RunIsolatedChild(
			[ & ]() -> bool {
				return checkRejected( []() {
					Program p;
					(void)p.getInteger( -1 );
				} );
			},
			"Program::getInteger(-1) bounds check" ),
		"Program::getInteger(-1) rejects out-of-bounds register" );

	Check( RunIsolatedChild(
			[ & ]() -> bool {
				return checkRejected( []() {
					Program p;
					p.setInteger( MAX_REGS, 99 );
				} );
			},
			"Program::setInteger(MAX_REGS) bounds check" ),
		"Program::setInteger(MAX_REGS) rejects out-of-bounds register" );

	Check( RunIsolatedChild(
			[ & ]() -> bool {
				return checkRejected( []() {
					Program localProg;
					localProg.BeginCompilation();
					localProg.numstatements = 1;
					localProg.statements[ 0 ].op = OP_DONE;

					dfunction_t fn;
					fn.s_file = "bounds.dfscript";
					fn.s_name = "oob_entry";
					fn.first_statement = 999999;
					fn.parm_start = 0;
					fn.parm_total = 0;
					fn.locals = 0;

					Interpreter interp;
					interp.program = &localProg;
					interp.EnterFunction( &fn );
					interp.Execute( nullptr );
				} );
			},
			"Interpreter::Execute OOB statement check" ),
		"Interpreter::Execute rejects out-of-bounds statement index cleanly" );
#endif

	// dfunction_t::Archive rejects numparms > MAX_PARMS cleanly.
	{
		dfunction_t fn;
		fn.s_name = "parm_test";
		fn.s_file = "bounds.dfscript";
		fn.numparms = 0;
		fn.minparms = 0x11223344;

		Archiver saveArc;
		Check( saveArc.Create( "mem://bad_fn_parms.arc", false ) != 0,
			"Archiver::Create succeeds for dfunction_t numparms test" );
		fn.Archive( saveArc );
		saveArc.Close();

		auto &bytes = gMemVfs.files[ "mem://bad_fn_parms.arc" ];
		bool patched = false;
		const uint8_t marker[ 4 ] = { 0x44, 0x33, 0x22, 0x11 };
		const uint8_t zero4[ 4 ] = { 0, 0, 0, 0 };
		const uint8_t badParms[ 4 ] = { 0x00, 0x04, 0x00, 0x00 }; // 1024 > MAX_PARMS
		for ( size_t i = 8; i + 4 <= bytes.size(); ++i ) {
			if ( std::memcmp( bytes.data() + i, marker, 4 ) == 0 ) {
				if ( std::memcmp( bytes.data() + i - 4, zero4, 4 ) == 0 ) {
					std::memcpy( bytes.data() + i - 4, badParms, 4 );
					patched = true;
				} else if ( std::memcmp( bytes.data() + i - 8, zero4, 4 ) == 0 ) {
					std::memcpy( bytes.data() + i - 8, badParms, 4 );
					patched = true;
				}
				break;
			}
		}
		Check( patched, "Test setup patched dfunction_t numparms > MAX_PARMS" );

		auto runBadFnLoad = []() -> bool {
			Archiver loadArc;
			if ( !loadArc.Read( "mem://bad_fn_parms.arc", false ) ) {
				return true;
			}
			dfunction_t loadedFn;
			loadedFn.Archive( loadArc );
			loadArc.Close();
			return !loadArc.NoErrors();
		};
#if !defined(_WIN32)
		Check( RunIsolatedChild( runBadFnLoad, "dfunction_t numparms > MAX_PARMS check" ),
			"dfunction_t::Archive rejects numparms > MAX_PARMS cleanly" );
#else
		Check( runBadFnLoad(),
			"dfunction_t::Archive rejects numparms > MAX_PARMS cleanly" );
#endif
	}

	// Archiver::Close rejects out-of-range fixup->index via FileError cleanly.
	{
		def_t target;
		target.name = "fixup_target";
		target._onDefList = false;
		target.type = nullptr;
		def_t *ptr = &target;

		Archiver saveArc;
		Check( saveArc.Create( "mem://bad_fixup.arc", false ) != 0,
			"Archiver::Create succeeds for fixup->index test" );
		saveArc.ArchiveObject( &target );
		saveArc.ArchiveObjectPointer( reinterpret_cast<Class **>( &ptr ) );
		saveArc.Close();

		auto &bytes = gMemVfs.files[ "mem://bad_fixup.arc" ];
		if ( bytes.size() >= 4 ) {
			const uint8_t badIdx[ 4 ] = { 0x3f, 0x42, 0x0f, 0x00 }; // 999999
			std::memcpy( bytes.data() + bytes.size() - 4, badIdx, 4 );
		}

		auto runBadFixup = []() -> bool {
			gGiErrorCount = 0;
			gThrowOnError = false;
			Archiver loadArc;
			if ( !loadArc.Read( "mem://bad_fixup.arc", false ) ) {
				return true;
			}
			def_t loadedTarget;
			def_t *loadedPtr = nullptr;
			loadArc.ArchiveObject( &loadedTarget );
			loadArc.ArchiveObjectPointer( reinterpret_cast<Class **>( &loadedPtr ) );
			loadArc.Close();
			return !loadArc.NoErrors() && gGiErrorCount == 0;
		};
#if !defined(_WIN32)
		Check( RunIsolatedChild( runBadFixup, "Archiver fixup->index bounds check" ),
			"Archiver::Close rejects out-of-bounds fixup->index via FileError" );
#else
		Check( runBadFixup(),
			"Archiver::Close rejects out-of-bounds fixup->index via FileError" );
#endif
	}
}

bool RunLexerOversizedTokenCheck( const std::string &source ) {
	constexpr uint64_t kCanary = 0xCAFEBABE12345678ULL;
	struct GuardedLexer {
		Program prog;
		Lexer lex;
		uint64_t canary;
		GuardedLexer() : lex( prog ), canary( kCanary ) {}
	};

	GuardedLexer g;
	g.lex.SetSource( source.c_str() );
	bool threwParseError = false;
	try {
		g.lex.Lex();
	} catch ( const char * ) {
		threwParseError = true;
	}
	return threwParseError && g.canary == kCanary;
}

void TestRef05VmCleanupAndBounds() {
	Check( pr_opcodes[ OP_NOT_S ].type_a == &def_string,
		"REF-05: pr_opcodes[OP_NOT_S].type_a == &def_string" );

	const std::string oversizedStr = "\"" + std::string( 2500, 'x' ) + "\"";
	const std::string oversizedName( 2500, 'a' );
	const std::string oversizedNum( 2500, '1' );

#if !defined(_WIN32)
	Check( RunIsolatedChild(
			[ & ]() -> bool {
				return RunLexerOversizedTokenCheck( oversizedStr );
			},
			"REF-05 LexString oversized token rejection" ),
		"REF-05: Lexer::LexString rejects > 2048-char string literal via ParseError" );
	Check( RunIsolatedChild(
			[ & ]() -> bool {
				return RunLexerOversizedTokenCheck( oversizedName );
			},
			"REF-05 LexName oversized token rejection" ),
		"REF-05: Lexer::LexName rejects > 2048-char identifier via ParseError" );
	Check( RunIsolatedChild(
			[ & ]() -> bool {
				return RunLexerOversizedTokenCheck( oversizedNum );
			},
			"REF-05 LexNumber oversized token rejection" ),
		"REF-05: Lexer::LexNumber rejects > 2048-char number via ParseError" );

	Check( RunIsolatedChild(
			[]() -> bool {
				Interpreter interp;
				dstatement_t s65{};
				s65.op = 65; // null sentinel entry in pr_opcodes
				interp.PrintStatement( &s65 );
				dstatement_t s90{};
				s90.op = 90; // past pr_opcodes table end (< old 99 bound)
				interp.PrintStatement( &s90 );
				dstatement_t sOob{};
				sOob.op = 999;
				interp.PrintStatement( &sOob );
				return true;
			},
			"REF-05 PrintStatement invalid opcode bounds" ),
		"REF-05: Interpreter::PrintStatement handles invalid opcode indices safely" );
#else
	Check( RunLexerOversizedTokenCheck( oversizedStr ),
		"REF-05: Lexer::LexString rejects > 2048-char string literal via ParseError" );
	Check( RunLexerOversizedTokenCheck( oversizedName ),
		"REF-05: Lexer::LexName rejects > 2048-char identifier via ParseError" );
	Check( RunLexerOversizedTokenCheck( oversizedNum ),
		"REF-05: Lexer::LexNumber rejects > 2048-char number via ParseError" );

	Interpreter interp;
	dstatement_t s65{};
	s65.op = 65;
	interp.PrintStatement( &s65 );
	dstatement_t s90{};
	s90.op = 90;
	interp.PrintStatement( &s90 );
	dstatement_t sOob{};
	sOob.op = 999;
	interp.PrintStatement( &sOob );
#endif
}

void TestGate2RepairRegressions() {
	// 1. Event::operator= multi-arg preservation & self-assignment.
	{
		Event s;
		s.AddInteger( 11 );
		s.AddString( "warp" );

		Event dst;
		dst.AddInteger( 99 );
		dst = s;

		Check( dst.NumArgs() == 2,
			"Gate2: Event::operator= preserves all arguments (NumArgs == 2)" );
		Check( dst.NumArgs() >= 1 && dst.GetInteger( 1 ) == 11,
			"Gate2: Event::operator= preserves first integer argument" );
		Check( dst.NumArgs() >= 2 && std::strcmp( dst.GetString( 2 ), "warp" ) == 0,
			"Gate2: Event::operator= preserves second string argument" );

		Event &dstAlias = dst;
		dst = dstAlias;
		Check( dst.NumArgs() == 2 &&
			dst.GetInteger( 1 ) == 11 &&
			std::strcmp( dst.GetString( 2 ), "warp" ) == 0,
			"Gate2: Event::operator= self-assignment preserves all arguments" );
	}

	// 2. Level::Archive _earthquakes bounds validation (-5 and 2000000000).
	{
		size_t hdrSize = 0;
		{
			Archiver hdrArc;
			Check( hdrArc.Create( "mem://lvl_hdr.arc", false ) != 0,
				"Archiver::Create succeeds for level header size probe" );
			hdrArc.Close();
			hdrSize = gMemVfs.files[ "mem://lvl_hdr.arc" ].size();
		}

		level.Init();
		{
			Archiver saveArc;
			Check( saveArc.Create( "mem://lvl_base.arc", false ) != 0,
				"Archiver::Create succeeds for Level::Archive base" );
			level.Archive( saveArc );
			saveArc.Close();
		}

		const auto &baseBytes = gMemVfs.files[ "mem://lvl_base.arc" ];
		// Level::Archive starts with Class::Archive (empty), then ARC_Integer tag (4B) + int num (4B).
		const size_t countOfs = hdrSize + 4;
		const uint8_t zero4[ 4 ] = { 0, 0, 0, 0 };
		Check( countOfs + 4 <= baseBytes.size() &&
			std::memcmp( baseBytes.data() + countOfs, zero4, 4 ) == 0,
			"Test setup located _earthquakes count in Level archive" );

		auto runPatchedEarthquakeCount = [ & ]( int32_t badCount ) -> bool {
			std::vector<uint8_t> patched = baseBytes;
			std::memcpy( patched.data() + countOfs, &badCount, sizeof( badCount ) );
			gMemVfs.files[ "mem://lvl_bad_eq.arc" ] = std::move( patched );

			Archiver loadArc;
			if ( !loadArc.Read( "mem://lvl_bad_eq.arc", false ) ) {
				return true;
			}
			level.Archive( loadArc );
			loadArc.Close();
			return !loadArc.NoErrors();
		};

#if !defined(_WIN32)
		Check( RunIsolatedChild(
				[ & ]() -> bool {
					return runPatchedEarthquakeCount( -5 );
				},
				"Gate2 Level::Archive negative _earthquakes count" ),
			"Gate2: Level::Archive rejects negative _earthquakes count cleanly" );
		Check( RunIsolatedChild(
				[ & ]() -> bool {
					return runPatchedEarthquakeCount( 2000000000 );
				},
				"Gate2 Level::Archive oversized _earthquakes count" ),
			"Gate2: Level::Archive rejects oversized _earthquakes count cleanly" );
#else
		Check( runPatchedEarthquakeCount( -5 ),
			"Gate2: Level::Archive rejects negative _earthquakes count cleanly" );
		Check( runPatchedEarthquakeCount( 2000000000 ),
			"Gate2: Level::Archive rejects oversized _earthquakes count cleanly" );
#endif
	}

	// 3. EF2 live sound trigger classes registered.
	Check( getClass( "RandomSpeaker" ) != nullptr,
		"Gate2: RandomSpeaker class is registered" );
	Check( getClass( "TriggerMusic" ) != nullptr,
		"Gate2: TriggerMusic class is registered" );
	Check( getClass( "TriggerReverb" ) != nullptr,
		"Gate2: TriggerReverb class is registered" );

	// 4. EulerToQuat zero-angle & non-zero unit quaternion checks.
	{
		float zeroAng[ 3 ] = { 0.0f, 0.0f, 0.0f };
		float qZero[ 4 ] = { 9.0f, 9.0f, 9.0f, 9.0f };
		EulerToQuat( zeroAng, qZero );
		Check( std::fabs( qZero[ 0 ] ) < 1e-6f &&
			std::fabs( qZero[ 1 ] ) < 1e-6f &&
			std::fabs( qZero[ 2 ] ) < 1e-6f &&
			std::fabs( qZero[ 3 ] - 1.0f ) < 1e-6f,
			"Gate2: EulerToQuat({0,0,0}) produces identity quaternion {0,0,0,1}" );

		float negZeroAng[ 3 ] = { -0.0f, 0.0f, -0.0f };
		float qNegZero[ 4 ] = { 9.0f, 9.0f, 9.0f, 9.0f };
		EulerToQuat( negZeroAng, qNegZero );
		Check( std::fabs( qNegZero[ 0 ] ) < 1e-6f &&
			std::fabs( qNegZero[ 1 ] ) < 1e-6f &&
			std::fabs( qNegZero[ 2 ] ) < 1e-6f &&
			std::fabs( qNegZero[ 3 ] - 1.0f ) < 1e-6f,
			"Gate2: EulerToQuat({-0,0,-0}) produces identity quaternion {0,0,0,1}" );

		float rotAng[ 3 ] = { 15.0f, 45.0f, -30.0f };
		float qRot[ 4 ] = {};
		EulerToQuat( rotAng, qRot );
		const float normSq = qRot[ 0 ] * qRot[ 0 ] + qRot[ 1 ] * qRot[ 1 ] +
			qRot[ 2 ] * qRot[ 2 ] + qRot[ 3 ] * qRot[ 3 ];
		Check( std::fabs( normSq - 1.0f ) < 1e-4f,
			"Gate2: EulerToQuat(non-zero) produces unit quaternion" );
	}
}

} // namespace

int main() {
	InitGameImportStubs();
	L_InitEvents();

	TestSavegameVersionAndArchiveUseTypes();
	TestMalformedAndTruncatedArchives();
	TestEventPoolAndNullDelete();
	TestTypeAndEventPointerArchive();
	TestMorpheusVmBoundsChecks();
	TestRef05VmCleanupAndBounds();
	TestGate2RepairRegressions();

	L_ShutdownEvents();

	if ( gFailures > 0 ) {
		std::fprintf( stderr, "fgame_vm_archive_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "fgame_vm_archive_test: PASS\n" );
	return 0;
}
