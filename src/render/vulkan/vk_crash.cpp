// Symbolised crash reports, so a fault on the user's machine costs one run
// instead of a round of guessing.

// Ahead of every include: this suppression is read when <stdio.h> declares
// fopen, and tr_local.h pulls that in. The handler runs after the process is
// already lost, so the checked variant buys nothing, and the warning would fail
// a build configured with /WX.
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "tr_local.h"
#include "vk_local.h"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>
#include <string.h>

// A first-chance handler sees exceptions that are about to be handled normally
// as well as the fatal ones. Logging a bounded number of them keeps a benign
// early fault from hiding the real one, without letting a loop fill the disk.
#define DF3_CRASH_MAX_REPORTS 4
#define DF3_CRASH_MAX_FRAMES  64

static LONG  df3_crash_reports = 0;
static LONG  df3_crash_busy = 0;
static char  df3_crash_path[MAX_PATH];
static bool  df3_crash_symbols = false;

// Both of these have to be given back before this module can be unloaded: a
// handler the operating system still holds a pointer to, in memory that has
// been freed, is a jump into nothing on the next exception of any kind.
static PVOID df3_crash_vectored_handle = NULL;
static LPTOP_LEVEL_EXCEPTION_FILTER df3_crash_previous_filter = NULL;

static const char *df3_exception_name( DWORD code )
{
	switch ( code ) {
		case EXCEPTION_ACCESS_VIOLATION:      return "ACCESS_VIOLATION";
		case EXCEPTION_IN_PAGE_ERROR:         return "IN_PAGE_ERROR";
		case EXCEPTION_ILLEGAL_INSTRUCTION:   return "ILLEGAL_INSTRUCTION";
		case EXCEPTION_PRIV_INSTRUCTION:      return "PRIV_INSTRUCTION";
		case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "INT_DIVIDE_BY_ZERO";
		case EXCEPTION_STACK_OVERFLOW:        return "STACK_OVERFLOW";
		case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "ARRAY_BOUNDS_EXCEEDED";
		case EXCEPTION_DATATYPE_MISALIGNMENT: return "DATATYPE_MISALIGNMENT";
		default:                              return NULL;
	}
}

// C++ exceptions, debugger thread names and breakpoints all arrive here too and
// are none of our business.
static bool df3_exception_is_fatal( DWORD code )
{
	return df3_exception_name( code ) != NULL;
}

static void df3_crash_write_frame( FILE *f, DWORD64 address, int index )
{
	// Fixed buffer: SYMBOL_INFO is a header followed by the name, so the
	// allocation has to cover both and MAX_SYM_NAME is the documented bound.
	char        buffer[sizeof( SYMBOL_INFO ) + MAX_SYM_NAME];
	SYMBOL_INFO *symbol = (SYMBOL_INFO *)buffer;
	DWORD64     displacement = 0;
	IMAGEHLP_MODULE64 module;
	IMAGEHLP_LINE64   line;
	DWORD             lineDisplacement = 0;
	const HANDLE      process = GetCurrentProcess();

	memset( buffer, 0, sizeof( buffer ) );
	symbol->SizeOfStruct = sizeof( SYMBOL_INFO );
	symbol->MaxNameLen = MAX_SYM_NAME;

	memset( &module, 0, sizeof( module ) );
	module.SizeOfStruct = sizeof( module );

	fprintf( f, "  %2d  0x%016llx", index, (unsigned long long)address );

	// The module and the offset inside it are printed unconditionally. Without
	// symbols they are still enough to resolve the frame by hand against the
	// PDB that CI packaged next to the binary.
	if ( df3_crash_symbols && SymGetModuleInfo64( process, address, &module ) ) {
		fprintf( f, "  %s+0x%llx", module.ModuleName,
			(unsigned long long)( address - module.BaseOfImage ) );
	}

	if ( df3_crash_symbols && SymFromAddr( process, address, &displacement, symbol ) ) {
		fprintf( f, "  %s+0x%llx", symbol->Name, (unsigned long long)displacement );

		memset( &line, 0, sizeof( line ) );
		line.SizeOfStruct = sizeof( line );
		if ( SymGetLineFromAddr64( process, address, &lineDisplacement, &line ) ) {
			fprintf( f, "  (%s:%lu)", line.FileName, (unsigned long)line.LineNumber );
		}
	}

	fprintf( f, "\n" );
}

static void df3_crash_write_report( FILE *f, EXCEPTION_POINTERS *ep, const char *origin )
{
	const EXCEPTION_RECORD *record = ep->ExceptionRecord;
	CONTEXT       context = *ep->ContextRecord;
	STACKFRAME64  frame;
	const HANDLE  process = GetCurrentProcess();
	const HANDLE  thread = GetCurrentThread();
	int           i;

	fprintf( f, "\n=== DF3 crash report (%s) ===\n", origin );
	fprintf( f, "exception: 0x%08lx %s\n", (unsigned long)record->ExceptionCode,
		df3_exception_name( record->ExceptionCode ) );
	fprintf( f, "address:   0x%016llx\n", (unsigned long long)(DWORD64)record->ExceptionAddress );

	if ( record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2 ) {
		static const char *access[] = { "read", "write", "execute" };
		const ULONG_PTR kind = record->ExceptionInformation[0];
		fprintf( f, "operation: %s of 0x%016llx\n",
			kind < 3 ? access[kind] : "?",
			(unsigned long long)record->ExceptionInformation[1] );
	}

	fprintf( f, "thread:    %lu\n", (unsigned long)GetCurrentThreadId() );
	fprintf( f, "stack:\n" );

	memset( &frame, 0, sizeof( frame ) );
#if defined( _M_X64 ) || defined( __x86_64__ )
	frame.AddrPC.Offset = context.Rip;
	frame.AddrFrame.Offset = context.Rbp;
	frame.AddrStack.Offset = context.Rsp;
	const DWORD machine = IMAGE_FILE_MACHINE_AMD64;
#else
	frame.AddrPC.Offset = context.Eip;
	frame.AddrFrame.Offset = context.Ebp;
	frame.AddrStack.Offset = context.Esp;
	const DWORD machine = IMAGE_FILE_MACHINE_I386;
#endif
	frame.AddrPC.Mode = AddrModeFlat;
	frame.AddrFrame.Mode = AddrModeFlat;
	frame.AddrStack.Mode = AddrModeFlat;

	for ( i = 0; i < DF3_CRASH_MAX_FRAMES; i++ ) {
		if ( !StackWalk64( machine, process, thread, &frame, &context, NULL,
				SymFunctionTableAccess64, SymGetModuleBase64, NULL ) ) {
			break;
		}
		if ( frame.AddrPC.Offset == 0 ) {
			break;
		}
		df3_crash_write_frame( f, frame.AddrPC.Offset, i );
	}

	fprintf( f, "=== end of report ===\n" );
	fflush( f );
}

static LONG df3_crash_handle( EXCEPTION_POINTERS *ep, const char *origin )
{
	FILE *f;

	if ( !df3_exception_is_fatal( ep->ExceptionRecord->ExceptionCode ) ) {
		return EXCEPTION_CONTINUE_SEARCH;
	}
	if ( InterlockedIncrement( &df3_crash_reports ) > DF3_CRASH_MAX_REPORTS ) {
		return EXCEPTION_CONTINUE_SEARCH;
	}
	// A fault inside the handler would otherwise recurse until the stack ends.
	if ( InterlockedExchange( &df3_crash_busy, 1 ) != 0 ) {
		return EXCEPTION_CONTINUE_SEARCH;
	}

	f = fopen( df3_crash_path, "a" );
	if ( f != NULL ) {
		df3_crash_write_report( f, ep, origin );
		fclose( f );
	}

	InterlockedExchange( &df3_crash_busy, 0 );

	// Never swallow the exception: whatever would have happened without this
	// handler still happens, so behaviour under test is the shipped behaviour.
	return EXCEPTION_CONTINUE_SEARCH;
}

static LONG CALLBACK df3_crash_vectored( EXCEPTION_POINTERS *ep )
{
	return df3_crash_handle( ep, "first chance" );
}

static LONG WINAPI df3_crash_unhandled( EXCEPTION_POINTERS *ep )
{
	df3_crash_handle( ep, "unhandled" );

	// Whatever was there before this module loaded still gets its turn.
	if ( df3_crash_previous_filter != NULL ) {
		return df3_crash_previous_filter( ep );
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

void vk_install_crash_handler( void )
{
	char *slash;

	if ( df3_crash_vectored_handle != NULL ) {
		return; // already installed in this load of the module
	}

	// One place for logs, and it is the write directory.
	const char *home = Cvar_VariableString( "fs_homepath" );

	if ( home != NULL && home[0] != '\0' ) {
		Com_sprintf( df3_crash_path, sizeof( df3_crash_path ), "%s\\logs", home );
		CreateDirectoryA( df3_crash_path, NULL );
		Com_sprintf( df3_crash_path, sizeof( df3_crash_path ),
			"%s\\logs\\df3_crash.txt", home );
	} else {
		if ( GetModuleFileNameA( NULL, df3_crash_path, sizeof( df3_crash_path ) ) == 0 ) {
			return;
		}
		slash = strrchr( df3_crash_path, '\\' );
		if ( slash == NULL ) {
			return;
		}
		Q_strncpyz( slash + 1, "df3_crash.txt",
			(int)( sizeof( df3_crash_path ) - ( slash + 1 - df3_crash_path ) ) );
	}

	SymSetOptions( SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME | SYMOPT_LOAD_LINES );
	df3_crash_symbols = SymInitialize( GetCurrentProcess(), NULL, TRUE ) != FALSE;

	// Last in the vectored chain, so a handler that legitimately deals with the
	// exception gets it first; plus the unhandled filter, because a vectored
	// handler can be unregistered by anything else in the process.
	df3_crash_vectored_handle = AddVectoredExceptionHandler( 0, df3_crash_vectored );
	df3_crash_previous_filter = SetUnhandledExceptionFilter( df3_crash_unhandled );

	CL_RefPrintf( PRINT_ALL, "DF3: crash reports go to %s%s\n", df3_crash_path,
		df3_crash_symbols ? "" : " (no symbols, addresses only)" );
}

void vk_remove_crash_handler( void )
{
	if ( df3_crash_vectored_handle != NULL ) {
		RemoveVectoredExceptionHandler( df3_crash_vectored_handle );
		df3_crash_vectored_handle = NULL;
	}

	// Put back what we replaced - unless somebody installed a filter after we
	// did, in which case theirs is the one that belongs there and we have just
	// removed it by accident.
	{
		LPTOP_LEVEL_EXCEPTION_FILTER current =
			SetUnhandledExceptionFilter( df3_crash_previous_filter );
		if ( current != df3_crash_unhandled ) {
			SetUnhandledExceptionFilter( current );
		}
	}
	df3_crash_previous_filter = NULL;

	if ( df3_crash_symbols ) {
		SymCleanup( GetCurrentProcess() );
		df3_crash_symbols = false;
	}

	// The next load of this module installs again, and appends to the same
	// file, so a report from before a vid_restart is not lost.
	df3_crash_path[0] = '\0';
}

// The same symbol lookup the crash frames use, exposed for a caller that has an
// address and no exception: the shutdown census, which records the return
// address of whoever created a Vulkan object and has to say where that was.
void vk_symbolise_address( uint64_t address, char *out, size_t outSize )
{
	char        buffer[sizeof( SYMBOL_INFO ) + MAX_SYM_NAME];
	SYMBOL_INFO *symbol = (SYMBOL_INFO *)buffer;
	DWORD64     displacement = 0;
	IMAGEHLP_LINE64 line;
	DWORD           lineDisplacement = 0;
	const HANDLE    process = GetCurrentProcess();

	if ( outSize == 0 ) {
		return;
	}

	Com_sprintf( out, (int)outSize, "0x%016llx", (unsigned long long)address );

	if ( !df3_crash_symbols ) {
		return;
	}

	memset( buffer, 0, sizeof( buffer ) );
	symbol->SizeOfStruct = sizeof( SYMBOL_INFO );
	symbol->MaxNameLen = MAX_SYM_NAME;

	if ( !SymFromAddr( process, (DWORD64)address, &displacement, symbol ) ) {
		return;
	}

	memset( &line, 0, sizeof( line ) );
	line.SizeOfStruct = sizeof( line );

	if ( SymGetLineFromAddr64( process, (DWORD64)address, &lineDisplacement, &line ) ) {
		Com_sprintf( out, (int)outSize, "%s (%s:%lu)", symbol->Name,
			line.FileName, (unsigned long)line.LineNumber );
	} else {
		Com_sprintf( out, (int)outSize, "%s+0x%llx", symbol->Name,
			(unsigned long long)displacement );
	}
}

#else // _WIN32

// Linux gets a core file and a debugger, which is strictly better than anything
// this would produce.
void vk_install_crash_handler( void )
{
}

void vk_remove_crash_handler( void )
{
}

void vk_symbolise_address( uint64_t address, char *out, size_t outSize )
{
	if ( outSize == 0 ) {
		return;
	}

	Com_sprintf( out, (int)outSize, "0x%016llx", (unsigned long long)address );
}

#endif // _WIN32
