/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-04: Red-to-green acceptance tests for core fgame UB & memory bugs.

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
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
#include "gamecvars.h"
#include "interpreter.h"
#include "listener.h"

void G_Error( int level, const char *fmt, ... );

namespace {

int gFailures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

#if defined(__GNUC__) || defined(__clang__)
#define HZ_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HZ_NOINLINE __declspec(noinline)
#else
#define HZ_NOINLINE
#endif

struct MemFileEntry {
	std::vector<uint8_t> data;
	size_t cursor = 0;
};

struct MemVfsState {
	std::unordered_map<std::string, std::vector<uint8_t>> files;
	std::unordered_map<fileHandle_t, std::pair<std::string, MemFileEntry>> openWrites;
	fileHandle_t nextHandle = 1;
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
	std::fprintf( stderr, "StubError: %s\n", buf );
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

void InitGameImportStubs() {
	gMemVfs.files.clear();
	gMemVfs.openWrites.clear();
	gMemVfs.nextHandle = 1;

	gi.Malloc = StubMalloc;
	gi.Free = StubFree;
	gi.Printf = StubPrintf;
	gi.DPrintf = StubPrintf;
	gi.WPrintf = StubPrintf;
	gi.WDPrintf = StubPrintf;
	gi.DebugPrintf = StubPrintf;
	gi.Error = StubError;

	gi.FS_FOpenFileWrite = StubFSOpenWrite;
	gi.FS_Write = StubFSWrite;
	gi.FS_FTell = StubFSTell;
	gi.FS_FSeek = StubFSSeek;
	gi.FS_FCloseFile = StubFSClose;
	gi.FS_ReadFile = StubFSReadFile;
	gi.FS_FreeFile = StubFSFreeFile;

	static cvar_t dummyScrPrintFuncCalls = {};
	scr_printfunccalls = &dummyScrPrintFuncCalls;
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

void TestClassNewDeleteAndAlignment() {
	Class *p = new Class();
	const auto addr = reinterpret_cast<std::uintptr_t>( p );
	Check( p != nullptr, "new Class() returns non-null" );
	Check( ( addr % 16u ) == 0u,
		"Class::operator new returns 16-byte aligned pointer" );
	Check( ( addr % alignof( std::max_align_t ) ) == 0u,
		"Class::operator new satisfies max_align_t alignment" );
	delete p;

#if !defined(_WIN32)
	const bool deleteNullOk = RunIsolatedChild(
		[]() -> bool {
			Class *nullObj = nullptr;
			delete nullObj;
			Class::operator delete( nullptr );
			return true;
		},
		"Class::operator delete(nullptr)" );
	Check( deleteNullOk, "Class::operator delete(nullptr) does not crash" );
#else
	Class *nullObj = nullptr;
	delete nullObj;
	Class::operator delete( nullptr );
#endif
}

void TestEventVarCopy() {
	Event dummy;

	EventVar strOrig( "enterprise" );
	EventVar strCopy( strOrig );
	const char *copiedStr = strCopy.GetString( dummy );
	Check( copiedStr != nullptr && std::strcmp( copiedStr, "enterprise" ) == 0,
		"EventVar copy constructor preserves stringValue" );

	EventVar vecOrig( Vector( 1.0f, 2.0f, 3.0f ) );
	EventVar vecCopy( vecOrig );
	const Vector copiedVec = vecCopy.GetVector( dummy );
	Check( std::fabs( copiedVec.x - 1.0f ) < 1e-5f &&
		std::fabs( copiedVec.y - 2.0f ) < 1e-5f &&
		std::fabs( copiedVec.z - 3.0f ) < 1e-5f,
		"EventVar copy constructor preserves vectorValue" );
}

bool RunEventArchiveReturnTypeRoundTrip() {
	Event ev( "game04_ret_test", EV_DEFAULT, "@i", "ret", "Test event with return type." );
	ev.SetupDocumentation();
	if ( ev.getReturnType() == nullptr ) {
		std::fprintf( stderr, "Event::SetupDocumentation did not populate returntype\n" );
		return false;
	}

	Archiver saveArc;
	if ( !saveArc.Create( "mem://event_ret.arc", false ) ) {
		return false;
	}
	ev.Archive( saveArc );
	saveArc.Close();
	if ( !saveArc.NoErrors() ) {
		return false;
	}

	Archiver loadArc;
	if ( !loadArc.Read( "mem://event_ret.arc", false ) ) {
		return false;
	}
	Event restored;
	restored.Archive( loadArc );
	loadArc.Close();
	if ( !loadArc.NoErrors() ) {
		return false;
	}

	EventArgDef *ret = restored.getReturnType();
	if ( ret == nullptr ) {
		return false;
	}
	return ret->getType() == IS_INTEGER && std::strcmp( ret->getName(), "ret" ) == 0;
}

void TestEventArchiveReturnType() {
#if !defined(_WIN32)
	const bool ok = RunIsolatedChild(
		[]() -> bool {
			return RunEventArchiveReturnTypeRoundTrip();
		},
		"Event::Archive with non-null returntype" );
	Check( ok, "Event::Archive round-trips non-null returntype cleanly" );
#else
	Check( RunEventArchiveReturnTypeRoundTrip(),
		"Event::Archive round-trips non-null returntype cleanly" );
#endif
}

void TestInterpreterStackTraceBounds() {
	dfunction_t fn;
	fn.s_file = "test.dfscript";
	fn.s_name = "deep_recurse";
	fn.first_statement = 1;
	fn.parm_start = 0;
	fn.parm_total = 0;
	fn.locals = 0;

	Interpreter *interp = new Interpreter();
	for ( int i = 0; i < MAX_STACK_DEPTH; ++i ) {
		interp->EnterFunction( &fn );
	}

	{
		Archiver beforeArc;
		Check( beforeArc.Create( "mem://interp_before.arc", false ) != 0,
			"Archiver::Create succeeds before StackTrace" );
		interp->Archive( beforeArc );
		beforeArc.Close();
	}

	interp->StackTrace();

	{
		Archiver afterArc;
		Check( afterArc.Create( "mem://interp_after.arc", false ) != 0,
			"Archiver::Create succeeds after StackTrace" );
		interp->Archive( afterArc );
		afterArc.Close();
	}

	const auto itBefore = gMemVfs.files.find( "mem://interp_before.arc" );
	const auto itAfter = gMemVfs.files.find( "mem://interp_after.arc" );
	Check( itBefore != gMemVfs.files.end() && itAfter != gMemVfs.files.end() &&
		itBefore->second == itAfter->second,
		"Interpreter::StackTrace at pr_depth == MAX_STACK_DEPTH does not corrupt adjacent state" );

	delete interp;
}

HZ_NOINLINE void ThrowGErrorHelper() {
	G_Error( 0, "warp core breach %d", 42 );
}

HZ_NOINLINE void ClobberStack() {
	volatile char buf[ 8192 ];
	for ( size_t i = 0; i < sizeof( buf ); ++i ) {
		buf[ i ] = 'X';
	}
}

void TestGErrorExceptionIntegrity() {
	bool caught = false;
	try {
		ThrowGErrorHelper();
	} catch ( const char *msg ) {
		caught = true;
		ClobberStack();
		Check( msg != nullptr && std::strcmp( msg, "warp core breach 42" ) == 0,
			"G_Error exception const char* remains intact after stack unwind and clobber" );
	} catch ( const std::exception &ex ) {
		caught = true;
		ClobberStack();
		Check( std::strcmp( ex.what(), "warp core breach 42" ) == 0,
			"G_Error std::exception remains intact after stack unwind and clobber" );
	}
	Check( caught, "G_Error throws a catchable exception" );
}

} // namespace

int main() {
	InitGameImportStubs();
	TestClassNewDeleteAndAlignment();
	TestEventVarCopy();
	TestEventArchiveReturnType();
	TestInterpreterStackTraceBounds();
	TestGErrorExceptionIntegrity();

	if ( gFailures > 0 ) {
		std::fprintf( stderr, "fgame_core_ub_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "fgame_core_ub_test: PASS\n" );
	return 0;
}
