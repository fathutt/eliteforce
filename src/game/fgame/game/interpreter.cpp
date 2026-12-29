//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/interpreter.cpp                            $
// $Revision:: 22                                                             $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 1999 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// 

#include <bit>
#include "_pch_cpp.h"
#include "interpreter.h"
#include "program.h"
#include "compiler.h"
#include "scriptmaster.h"
#include "scriptslave.h"
#include "camera.h"

CLASS_DECLARATION( Listener, Interpreter, NULL )
{
	{ &EV_ScriptThread_Execute,						&Interpreter::Execute },

	{ NULL, NULL }
};

void Interpreter::Archive( Archiver &arc )
{
	int i;

	Listener::Archive( arc );

	arc.ArchiveInteger( &pr_depth );
	if ( !arc.NoErrors() )
	{
		return;
	}
	if ( pr_depth < 0 || pr_depth > MAX_STACK_DEPTH )
	{
		arc.FileError( "Interpreter::Archive: invalid pr_depth %d.", pr_depth );
		pr_depth = 0;
		return;
	}

	for ( i = 0; i < pr_depth; i++ ) 
	{
		arc.ArchiveInteger( &pr_stack[i].s );
		arc.ArchiveObjectPointer( ( Class ** )&pr_stack[i].f );
		arc.ArchiveInteger( &pr_stack[i].stackbase );
	}

	for ( i = 0; i < LOCALSTACK_SIZE; i++ )
	{
		arc.ArchiveByte( &localstack_type[i] );
	}
	for ( i = 0; i < LOCALSTACK_SIZE; i++ )
	{
		arc.ArchiveInteger( &localstack[i] );
	}
	arc.ArchiveInteger( &localstack_used );
	arc.ArchiveInteger( &localstack_base );
	if ( !arc.NoErrors() )
	{
		return;
	}
	if ( localstack_used < 0 || localstack_used > LOCALSTACK_SIZE ||
		localstack_base < -LOCALSTACK_SIZE || localstack_base >= LOCALSTACK_SIZE )
	{
		arc.FileError( "Interpreter::Archive: invalid localstack bounds (used=%d base=%d).", localstack_used, localstack_base );
		localstack_used = 0;
		localstack_base = 0;
		return;
	}

	arc.ArchiveBool( &pr_trace );
	arc.ArchiveObjectPointer( ( Class ** )&pr_xfunction );
	arc.ArchiveInteger( &pr_xstatement );

//	arc.ArchiveObjectPointer( ( Class ** )&program );	// shouldn't need this since only one program object
	arc.ArchiveInteger( &instruction_pointer );
	arc.ArchiveBool( &doneProcessing );
	arc.ArchiveBool( &threadDying );

	updateList.Archive( arc );

	arc.ArchiveInteger( &threadNum );
	arc.ArchiveString( &threadName );
}


/*
============
GlobalString

Returns a string with a description and the contents of a global,
padded to 20 field width
============
*/
const char *Interpreter::GlobalString( int )
{
	return "";
}

const char *Interpreter::GlobalStringNoContents( int )
{
	return "";
}

/*
=================
PrintStatement
=================
*/
void Interpreter::PrintStatement( const dstatement_t *s )
{
	int i;

	if ( !s )
	{
		return;
	}

	if ( ( unsigned )s->op >= ( unsigned )OP_COUNT ||
		( size_t )s->op >= pr_opcode_count ||
		!pr_opcodes[ s->op ].name ||
		!pr_opcodes[ s->op ].opname )
	{
		Com_Printf( "<BAD_OP:%u>\n", ( unsigned )s->op );
		return;
	}

	Com_Printf( "%s ", pr_opcodes[ s->op ].name );

	i = static_cast<int>( strlen( pr_opcodes[ s->op ].name ) );
	for( ; i < 10; i++ )
	{
		Com_Printf( " " );
	}
	
	if ( ( s->op == OP_IF ) || ( s->op == OP_IFNOT ) )
	{
		Com_Printf( "%sbranch %i", GlobalString( s->a ), s->b );
	}
	else if ( s->op == OP_GOTO )
	{
		Com_Printf( "branch %i", s->a );
	}
	else if ( ( unsigned )( s->op - OP_STORE_F ) < 6 )
	{
		Com_Printf( "%s", GlobalString( s->a ) );
		Com_Printf( "%s", GlobalStringNoContents( s->b ) );
	}
	else
	{
		if ( s->a )
		{
			Com_Printf( "%s", GlobalString( s->a ) );
		}
		if ( s->b )
		{
			Com_Printf( "%s", GlobalString( s->b ) );
		}
		if ( s->c )
		{
			Com_Printf( "%s", GlobalStringNoContents( s->c ) );
		}
	}
	
	Com_Printf( "\n" );
}

/*
============
StackTrace
============
*/
void Interpreter::StackTrace( void )
{
	dfunction_t	*f;
	int			i;
	
	// anything less than zero will be bad
	if ( pr_depth <= 0 )
	{
		Com_Printf( "<NO STACK>\n" );
		return;
	}
	
	if ( pr_depth < MAX_STACK_DEPTH )
	{
		pr_stack[ pr_depth ].f = pr_xfunction;
		i = pr_depth;
	}
	else
	{
		if ( !pr_xfunction )
		{
			Com_Printf( "<NO FUNCTION>\n" );
		}
		else
		{
			Com_Printf( "%12s : %s\n", pr_xfunction->s_file.c_str(), pr_xfunction->s_name.c_str() );
		}
		i = MAX_STACK_DEPTH - 1;
	}
	for( ; i >= 0; i-- )
	{
		f = pr_stack[ i ].f;
		
		if ( !f )
		{
			Com_Printf( "<NO FUNCTION>\n" );
		}
		else
		{
			Com_Printf( "%12s : %s\n", f->s_file.c_str(), f->s_name.c_str() );
		}
	}
}

/*
============
Profile

============
*/
void Interpreter::Profile( void )
{
	dfunction_t	*f;
	dfunction_t *best;
	int			max;
	int			num;
	int			i;
	
	num = 0;
	do
	{
		max = 0;
		best = NULL;
		for( i = 0; i < program->numfunctions; i++ )
		{
			f = &program->functions[ i ];
			if ( f->profile > max )
			{
				max = f->profile;
				best = f;
			}
		}
		   
		if ( best )
		{
			if ( num < 10 )
			{
				Com_Printf( "%7i %s\n", best->profile, best->s_name.c_str() );
			}
			   
			num++;
			best->profile = 0;
		}
	}
	while( best );
}

/*
============
RunError

Aborts the currently executing function
============
*/
void Interpreter::RunError( const char *error, ... )
{
	va_list	argptr;
	char		string[ 1024 ];
	
	va_start( argptr, error );
	vsnprintf( string, sizeof( string ), error, argptr );
	va_end( argptr );
	
	//PrintStatement( program->statements + pr_xstatement );
	StackTrace();
	Com_Printf( "%s\n", string );
	
	// dump the stack so host_error can shutdown functions
	pr_depth = 0;
	
	gi.Error( ERR_DROP, "Program error" );
}
/*
====================
Interpreter::EntityError
Prints an error message and stack trace when an entity error is found.
====================
*/
void Interpreter::NullEntityError( const dstatement_t* statement )
{
	const char *fname = ( statement && statement->file > 0 && statement->file <= program->filenames.NumObjects() )
		? program->filenames[ statement->file - 1 ].c_str()
		: "<unknown>";
	str filename( fname );
	Com_Printf( "===============================================\n\n" );
	gi.WDPrintf( "Null entity referenced in %s on line %d\n", filename.c_str(), statement ? statement->linenumber : 0 );
	Com_Printf( "Stack Trace follows:\n" );
	StackTrace();
	Com_Printf( "===============================================\n\n" );
}

/*
====================
ThreadCall

Copys the args from the calling thread's stack
====================
*/
void Interpreter::ThreadCall( const Interpreter *source, dfunction_t *newf, int args )
{
	int start;
	int i;
	
	if ( !source || !newf )
	{
		RunError( "ThreadCall: NULL source or function" );
		return;
	}
	if ( args < 0 || args > LOCALSTACK_SIZE || args > source->localstack_used )
	{
		RunError( "ThreadCall: invalid arg count %d (source used=%d)", args, source->localstack_used );
		return;
	}

	if ( scr_printfunccalls->integer )
		gi.Printf( "thread call - %s (ignore previous and next func call)\n", newf->s_name.c_str() );		
	
	Reset();
	start = source->localstack_used - args;
	for( i = 0; i < args; i++ )
	{
		localstack_type[ i ] = source->localstack_type[ start + i ];
		switch( localstack_type[ i ] )
		{
		case ev_string :
		{
			const int srcStrIdx = source->localstack[ start + i ];
			if ( srcStrIdx < 0 || static_cast<size_t>( srcStrIdx ) >= program->strings.size() )
			{
				RunError( "ThreadCall: string index %d out of range", srcStrIdx );
				return;
			}
			localstack[ i ] = program->AllocString();
			program->strings[ localstack[ i ] ].s = program->strings[ srcStrIdx ].s;
            break;
		}
			
		case ev_vector :
			if ( i + 2 >= args )
			{
				RunError( "ThreadCall: truncated vector argument" );
				return;
			}
            localstack[ i + 0 ] = source->localstack[ start + i + 0 ];
            localstack[ i + 1 ] = source->localstack[ start + i + 1 ];
            localstack[ i + 2 ] = source->localstack[ start + i + 2 ];
			
            // set the type of the other two to float to be safe
            localstack_type[ i + 1 ] = ev_float;
            localstack_type[ i + 2 ] = ev_float;
			
            // only add 2 since for loop will add 1
            i += 2;
            break;
			
		default :
            localstack[ i ] = source->localstack[ start + i ];
            break;
		}
	}
	
	localstack_used = args;
	localstack_base = 0;
	
	instruction_pointer = EnterFunction( newf );
	
	CancelEventsOfType( EV_ScriptThread_Execute );
	PostEvent( EV_ScriptThread_Execute, 0.0f );
}

/*
====================
EnterFunction

Returns the new program statement counter
====================
*/
int Interpreter::EnterFunction( dfunction_t *f )
{
	int i;
	int c;
	int off;
	int stackpos;
	etype_t type;
	
	if ( !f || !program )
	{
		RunError( "EnterFunction: NULL function or program" );
		return 0;
	}
	if ( f->numparms < 0 || f->numparms > MAX_PARMS )
	{
		RunError( "EnterFunction: invalid numparms %d", f->numparms );
		return 0;
	}
	if ( f->first_statement < 0 || f->first_statement >= program->numstatements ||
		static_cast<size_t>( f->first_statement ) >= program->statements.size() )
	{
		RunError( "EnterFunction: statement index %d out of range [0, %d)", f->first_statement, program->numstatements );
		return 0;
	}
	if ( pr_depth < 0 || pr_depth >= MAX_STACK_DEPTH )
	{
		RunError( "stack overflow" );
		return 0;
	}
	
	if ( scr_printfunccalls->integer )
		gi.Printf( "func call - %s\n", f->s_name.c_str() );		
	
	pr_stack[ pr_depth ].s = pr_xstatement;
	pr_stack[ pr_depth ].f = pr_xfunction;
	pr_stack[ pr_depth ].stackbase = localstack_base;
	pr_depth++;
	
	// allocate space on the stack for locals
	// parms are already on stack
	c = f->locals - f->parm_total;
	if ( c < 0 )
	{
		RunError( "EnterFunction: negative local count %d", c );
		return 0;
	}
	
	if ( localstack_used < 0 || localstack_used + c > LOCALSTACK_SIZE )
	{
		RunError( "EnterFuncton: locals stack overflow\n" );
		return 0;
	}
	
	off = f->parm_start + f->parm_total;
	if ( off < 0 || off + c > MAX_REGS )
	{
		RunError( "EnterFunction: parameter/local globals out of range (%d..%d)", off, off + c );
		return 0;
	}
	for( i = 0; i < c; i++ )
	{
		stackpos = localstack_used + i;
		
		if ( !program->pr_global_defs[ off + i ] || !program->pr_global_defs[ off + i ]->type )
		{
			RunError( "EnterFunction: missing global def at %d", off + i );
			return 0;
		}
		type = program->pr_global_defs[ off + i ]->type->type;
		
		localstack_type[ stackpos ] = type;
		switch( localstack_type[ stackpos ] )
		{
		case ev_string :
			localstack[ stackpos ] = program->AllocString();
            break;
			
		case ev_vector :
            if ( i + 2 >= c )
            {
				RunError( "EnterFunction: truncated vector local" );
				return 0;
            }
            localstack[ stackpos + 0 ] = program->getInteger( off + i + 0 );
            localstack[ stackpos + 1 ] = program->getInteger( off + i + 1 );
            localstack[ stackpos + 2 ] = program->getInteger( off + i + 2 );
			
            // set the type of the other two to float to be safe
            localstack_type[ stackpos + 1 ] = ev_float;
            localstack_type[ stackpos + 2 ] = ev_float;
			
            // only add 2 since for loop will add 1
            i += 2;
            break;
			
		default :
            localstack[ stackpos ] = program->getInteger( off + i );
            break;
		}
	}
	
	localstack_used += c;
	localstack_base = localstack_used - f->locals - 1;
	
	pr_xfunction = f;
	
	// offset the s++
	return f->first_statement - 1;
}

/*
====================
CleanupStack
====================
*/
void Interpreter::CleanupStack( int localstack_used_arg, int oldstacktop )
{
	int i;
	const int begin = ( localstack_used_arg < 0 ) ? 0 : localstack_used_arg;
	const int end = ( oldstacktop > LOCALSTACK_SIZE ) ? LOCALSTACK_SIZE : oldstacktop;
	
	// delete any strings that were on the stack
	for( i = begin; i < end; i++ ) 
	{
		if ( localstack_type[ i ] == ev_string )
		{
			const int strIdx = localstack[ i ];
			if ( strIdx > 0 && static_cast<size_t>( strIdx ) < program->strings.size() )
			{
				program->FreeString( strIdx );
			}
		}
		localstack_type[ i ] = ev_void;
	}
}

/*
====================
LeaveFunction
====================
*/
int Interpreter::LeaveFunction( void )
{
	int c;
	int oldstacktop;
	
	if ( pr_depth <= 0 )
	{
		gi.Error( ERR_DROP, "prog stack underflow" );
		return -1;
	}
	
	// remove locals from the stack
	c = pr_xfunction ? pr_xfunction->locals : 0;
	oldstacktop = localstack_used;
	localstack_used -= c;
	if ( localstack_used < 0 )
	{
		RunError( "LeaveFunction: locals stack underflow\n" );
		return -1;
	}
	
	assert( localstack_used == ( localstack_base + 1 ) );
	
	CleanupStack( localstack_used, oldstacktop );
	
	// up stack
	pr_depth--;
	pr_xfunction = pr_stack[ pr_depth ].f;
	localstack_base = pr_stack[ pr_depth ].stackbase;
	
	return pr_stack[ pr_depth ].s;
}

const char *param_types[] = {"void", "string", "float", "vector", "entity", "function" };

Event *Interpreter::EventForFunction( const dfunction_t *func, int args )
{
	Event *ev;
	int i;
	int pos;
	int start;
	
	if ( !func || !program )
	{
		RunError( "EventForFunction: NULL function or program" );
		return NULL;
	}
	if ( func->numparms < 0 || func->numparms > MAX_PARMS )
	{
		RunError( "EventForFunction: invalid numparms %d", func->numparms );
		return NULL;
	}
	if ( args < 0 || args > localstack_used || localstack_used > LOCALSTACK_SIZE )
	{
		RunError( "EventForFunction: invalid arg count %d (stack=%d)", args, localstack_used );
		return NULL;
	}
	if ( instruction_pointer < 0 || instruction_pointer >= program->numstatements ||
		static_cast<size_t>( instruction_pointer ) >= program->statements.size() )
	{
		RunError( "EventForFunction: instruction_pointer %d out of range", instruction_pointer );
		return NULL;
	}

	ev = new Event( func->eventnum );
	ev->SetSource( EV_FROM_SCRIPT );
	ev->SetThread( ( CThread * )this );
	ev->SetLineNumber( program->statements[ instruction_pointer ].linenumber );
	
	start = localstack_used - args;
	for( i = 0, pos = 0; pos < args; i++ )
	{
		if ( i >= func->numparms )
		{
			RunError( "EventForFunction: argument count overflow for %s", func->s_name.c_str() );
			delete ev;
			return NULL;
		}
		const int slotIdx = start + pos;
		const int rawVal = localstack[ slotIdx ];
		const byte expectedType = func->parm_type[ i ];
		const byte actualType = localstack_type[ slotIdx ];
		
		// remove this for shipping product.
		if (
			( expectedType != actualType ) &&
			( expectedType != ev_vector ) && 
			( actualType != ev_float )
			)
		{
			const char *expName = ( expectedType < 6 ) ? param_types[ expectedType ] : "unknown";
			const char *actName = ( actualType < 6 ) ? param_types[ actualType ] : "unknown";
			delete ev;
			RunError( "===============================\n"
				"Type mismatch on line %d. Func %s expected %s, got %s\n"
				"===============================\n", 
				program->statements[ instruction_pointer ].linenumber,
				func->s_name.c_str(),
				expName,
				actName );
			return NULL;
		}
		
		switch( expectedType )
		{
		case ev_string :
			if ( rawVal < 0 || static_cast<size_t>( rawVal ) >= program->strings.size() )
			{
				delete ev;
				RunError( "EventForFunction: string index %d out of range", rawVal );
				return NULL;
			}
            ev->AddString( program->strings[ rawVal ].s );
            break;
			
		case ev_float :
            ev->AddFloat( std::bit_cast<float>( rawVal ) );
            break;
			
		case ev_vector :
			if ( slotIdx + 2 >= LOCALSTACK_SIZE )
			{
				delete ev;
				RunError( "EventForFunction: vector argument out of stack bounds" );
				return NULL;
			}
            ev->AddVector( Vector(
				std::bit_cast<float>( localstack[ slotIdx + 0 ] ),
				std::bit_cast<float>( localstack[ slotIdx + 1 ] ),
				std::bit_cast<float>( localstack[ slotIdx + 2 ] ) ) );
            break;
			
		case ev_entity :
			if ( rawVal > 0 )
			{
				if ( rawVal >= game.maxentities )
				{
					gi.WDPrintf( "Bad entity number %d from line %d in the script\n", rawVal - 1, program->statements[ instruction_pointer ].linenumber );
				}
				else
				{
					ev->AddEntity( G_GetEntity( rawVal - 1 ) );
				}
			}
            else if ( rawVal < 0 )
			{
				TargetList *list;
				
				list = world->GetTargetList( -rawVal );
				if ( list )
				{
					ev->AddEntity( list->GetNextEntity( NULL ) );
				}
				else
				{
					ev->AddEntity( NULL );
				}
			}
            else
			{
				ev->AddEntity( NULL );
			}
            break;
            
		default:
            delete ev;
            RunError( "Bad type on builtin call" );
            return NULL;
		}
		
		pos += func->parm_size[ i ];
	}
	
	return ev;
}

void Interpreter::DoMove( void )
{
}

/*
====================
ExecuteProgram
====================
*/
void Interpreter::Execute( Event * )
{
	dstatement_t	*st;
	dfunction_t	   *newf;
	int		      runaway;
	int		      exitdepth;
	Listener       *obj;
	Entity         *ent;
	Event          *ev;
	char           text[ 128 ];
	int            i;
	int            n;
	TargetList     *list;
	int            oldstacktop;
	Interpreter    *newThread;
	int				stridx;
	
	if ( threadDying )
	{
		return;
	}
	if ( !program )
	{
		RunError( "Execute: NULL program" );
		return;
	}

	auto readInt = [this]( int reg, int component = 0 ) -> int
	{
		if ( reg < 0 )
		{
			const int idx = ( localstack_base - reg ) + component;
			if ( idx < 0 || idx >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: localstack read out of bounds (%d)", idx );
				return 0;
			}
			return localstack[ idx ];
		}
		const int idx = reg + component;
		if ( idx < 0 || idx >= MAX_REGS )
		{
			RunError( "Execute: pr_globals read out of bounds (%d)", idx );
			return 0;
		}
		return std::bit_cast<int>( program->pr_globals[ idx ] );
	};

	auto writeInt = [this]( int reg, int val, int component = 0 )
	{
		if ( reg < 0 )
		{
			const int idx = ( localstack_base - reg ) + component;
			if ( idx < 0 || idx >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: localstack write out of bounds (%d)", idx );
				return;
			}
			localstack[ idx ] = val;
			return;
		}
		const int idx = reg + component;
		if ( idx < 0 || idx >= MAX_REGS )
		{
			RunError( "Execute: pr_globals write out of bounds (%d)", idx );
			return;
		}
		program->pr_globals[ idx ] = std::bit_cast<float>( val );
	};

	auto readFloat = [this]( int reg, int component = 0 ) -> float
	{
		if ( reg < 0 )
		{
			const int idx = ( localstack_base - reg ) + component;
			if ( idx < 0 || idx >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: localstack read out of bounds (%d)", idx );
				return 0.0f;
			}
			return std::bit_cast<float>( localstack[ idx ] );
		}
		const int idx = reg + component;
		if ( idx < 0 || idx >= MAX_REGS )
		{
			RunError( "Execute: pr_globals read out of bounds (%d)", idx );
			return 0.0f;
		}
		return program->pr_globals[ idx ];
	};

	auto writeFloat = [this]( int reg, float val, int component = 0 )
	{
		if ( reg < 0 )
		{
			const int idx = ( localstack_base - reg ) + component;
			if ( idx < 0 || idx >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: localstack write out of bounds (%d)", idx );
				return;
			}
			localstack[ idx ] = std::bit_cast<int>( val );
			return;
		}
		const int idx = reg + component;
		if ( idx < 0 || idx >= MAX_REGS )
		{
			RunError( "Execute: pr_globals write out of bounds (%d)", idx );
			return;
		}
		program->pr_globals[ idx ] = val;
	};

	auto readVec = [&readFloat]( int reg, vec3_t out )
	{
		out[ 0 ] = readFloat( reg, 0 );
		out[ 1 ] = readFloat( reg, 1 );
		out[ 2 ] = readFloat( reg, 2 );
	};

	auto writeVec = [&writeFloat]( int reg, const vec3_t in )
	{
		writeFloat( reg, in[ 0 ], 0 );
		writeFloat( reg, in[ 1 ], 1 );
		writeFloat( reg, in[ 2 ], 2 );
	};

	auto readStringIdx = [this, &readInt]( int reg ) -> int
	{
		const int idx = readInt( reg );
		if ( idx < 0 || static_cast<size_t>( idx ) >= program->strings.size() )
		{
			RunError( "Execute: string index %d out of range [0, %zu)", idx, program->strings.size() );
			return 0;
		}
		return idx;
	};

	auto resolveFunc = [this, &readInt]( int reg ) -> dfunction_t *
	{
		const func_t fnum = readInt( reg );
		if ( !fnum )
		{
			RunError( "NULL function" );
			return NULL;
		}
		if ( fnum < 0 || fnum >= program->numfunctions || static_cast<size_t>( fnum ) >= program->functions.size() )
		{
			RunError( "Execute: function index %d out of range [0, %d)", fnum, program->numfunctions );
			return NULL;
		}
		dfunction_t *fn = &program->functions[ fnum ];
		if ( fn->numparms < 0 || fn->numparms > MAX_PARMS )
		{
			RunError( "Execute: function %s has invalid numparms %d", fn->s_name.c_str(), fn->numparms );
			return NULL;
		}
		return fn;
	};
	
	runaway = 100000;
	
	// clear the updateList so that all objects moved this frame are notified before they receive any commands
	// we have to do this here as well as in DoMove, since DoMove may not be called
	updateList.ClearObjectList();
	
	// make a stack frame
	exitdepth = 0;
	
	doneProcessing = false;
	while( !doneProcessing && !threadDying )
	{
		// next statement
		instruction_pointer++;
		if ( instruction_pointer < 0 || instruction_pointer >= program->numstatements ||
			static_cast<size_t>( instruction_pointer ) >= program->statements.size() )
		{
			RunError( "Execute: statement index %d out of range [0, %d)", instruction_pointer, program->numstatements );
			return;
		}
		
		st = &program->statements[ instruction_pointer ];
		
		if ( !--runaway )
		{
			RunError( "runaway loop error" );
		}
		
		if ( pr_xfunction )
		{
			pr_xfunction->profile++;
		}
		pr_xstatement = instruction_pointer;
		
		if ( pr_trace )
		{
			PrintStatement( st );
		}
		
		switch( st->op )
		{
		case OP_ADD_F:
			writeFloat( st->c, readFloat( st->a ) + readFloat( st->b ) );
			break;
			
		case OP_ADD_V:
		{
			vec3_t va, vb, vc;
			readVec( st->a, va );
			readVec( st->b, vb );
            VectorAdd( va, vb, vc );
			writeVec( st->c, vc );
			break;
		}
			
		case OP_ADD_S:
		{
			const int sa = readStringIdx( st->a );
			const int sb = readStringIdx( st->b );
			const int sc = readStringIdx( st->c );
            program->strings[ sc ].s = program->strings[ sa ].s + program->strings[ sb ].s;
			break;
		}
			
		case OP_ADD_FS:
		{
            snprintf( text, sizeof( text ), "%g", readFloat( st->a ) );
			const int sb = readStringIdx( st->b );
			const int sc = readStringIdx( st->c );
            program->strings[ sc ].s = text + program->strings[ sb ].s;
			break;
		}
			
		case OP_ADD_SF:
		{
            snprintf( text, sizeof( text ), "%g", readFloat( st->b ) );
			const int sa = readStringIdx( st->a );
			const int sc = readStringIdx( st->c );
            program->strings[ sc ].s = program->strings[ sa ].s + text;
			break;
		}
			
		case OP_ADD_VS:
		{
			vec3_t va;
			readVec( st->a, va );
			snprintf( text, sizeof( text ), "(%g %g %g)", va[0], va[1], va[2] );
			const int sb = readStringIdx( st->b );
			const int sc = readStringIdx( st->c );
			program->strings[ sc ].s = text + program->strings[ sb ].s;
			break;
		}
			
		case OP_ADD_SV:
		{
			vec3_t vb;
			readVec( st->b, vb );
			snprintf( text, sizeof( text ), "(%g %g %g)", vb[0], vb[1], vb[2] );
			const int sa = readStringIdx( st->a );
			const int sc = readStringIdx( st->c );
			program->strings[ sc ].s = program->strings[ sa ].s + text;
			break;
		}
			
		case OP_SUB_F:
			writeFloat( st->c, readFloat( st->a ) - readFloat( st->b ) );
			break;
			
		case OP_SUB_V:
		{
			vec3_t va, vb, vc;
			readVec( st->a, va );
			readVec( st->b, vb );
            VectorSubtract( va, vb, vc );
			writeVec( st->c, vc );
			break;
		}
			
		case OP_MUL_F:
			writeFloat( st->c, readFloat( st->a ) * readFloat( st->b ) );
			break;
			
		case OP_MUL_V:
		{
			vec3_t va, vb;
			readVec( st->a, va );
			readVec( st->b, vb );
            writeFloat( st->c, DotProduct( va, vb ) );
			break;
		}
			
		case OP_MUL_FV:
		{
			vec3_t vb, vc;
			readVec( st->b, vb );
            VectorScale( vb, readFloat( st->a ), vc );
			writeVec( st->c, vc );
			break;
		}
			
		case OP_MUL_VF:
		{
			vec3_t va, vc;
			readVec( st->a, va );
            VectorScale( va, readFloat( st->b ), vc );
			writeVec( st->c, vc );
			break;
		}
			
		case OP_DIV_F:
		{
			const float fb = readFloat( st->b );
            if ( fb != 0.0f )
			{
				writeFloat( st->c, readFloat( st->a ) / fb );
			}
            else
			{
				assert( 0 );
				writeFloat( st->c, 0.0f );
			}
			break;
		}
			
		case OP_BITAND:
			writeFloat( st->c, static_cast<float>( static_cast<int>( readFloat( st->a ) ) & static_cast<int>( readFloat( st->b ) ) ) );
			break;
			
		case OP_BITOR:
			writeFloat( st->c, static_cast<float>( static_cast<int>( readFloat( st->a ) ) | static_cast<int>( readFloat( st->b ) ) ) );
			break;
			
		case OP_GE:
			writeFloat( st->c, ( readFloat( st->a ) >= readFloat( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_LE:
			writeFloat( st->c, ( readFloat( st->a ) <= readFloat( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_GT:
			writeFloat( st->c, ( readFloat( st->a ) > readFloat( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_LT:
			writeFloat( st->c, ( readFloat( st->a ) < readFloat( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_AND:
			writeFloat( st->c, ( readFloat( st->a ) != 0.0f && readFloat( st->b ) != 0.0f ) ? 1.0f : 0.0f );
			break;
			
		case OP_OR:
			writeFloat( st->c, ( readFloat( st->a ) != 0.0f || readFloat( st->b ) != 0.0f ) ? 1.0f : 0.0f );
			break;
			
		case OP_NOT_F:
			writeFloat( st->c, ( readFloat( st->a ) == 0.0f ) ? 1.0f : 0.0f );
			break;
			
		case OP_NOT_V:
		{
			vec3_t va;
			readVec( st->a, va );
			writeFloat( st->c, ( !va[ 0 ] && !va[ 1 ] && !va[ 2 ] ) ? 1.0f : 0.0f );
			break;
		}
			
		case OP_NOT_S:
		{
			const int sa = readStringIdx( st->a );
			writeFloat( st->c, ( program->strings[ sa ].s.length() == 0 ) ? 1.0f : 0.0f );
			break;
		}
			
		case OP_NOT_FNC:
			writeFloat( st->c, ( !readInt( st->a ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_NOT_ENT:
			writeFloat( st->c, ( !readInt( st->a ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_EQ_F:
			writeFloat( st->c, ( readFloat( st->a ) == readFloat( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_EQ_V:
		{
			vec3_t va, vb;
			readVec( st->a, va );
			readVec( st->b, vb );
			writeFloat( st->c, ( ( va[ 0 ] == vb[ 0 ] ) && ( va[ 1 ] == vb[ 1 ] ) && ( va[ 2 ] == vb[ 2 ] ) ) ? 1.0f : 0.0f );
			break;
		}
			
		case OP_EQ_S:
		{
			const int sa = readStringIdx( st->a );
			const int sb = readStringIdx( st->b );
			writeFloat( st->c, ( !program->strings[ sa ].s.cmp( program->strings[ sb ].s ) ) ? 1.0f : 0.0f );
			break;
		}
			
		case OP_EQ_E:
			writeFloat( st->c, ( readInt( st->a ) == readInt( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_EQ_FNC:
			writeFloat( st->c, ( readInt( st->a ) == readInt( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_NE_F:
			writeFloat( st->c, ( readFloat( st->a ) != readFloat( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_NE_V:
		{
			vec3_t va, vb;
			readVec( st->a, va );
			readVec( st->b, vb );
			writeFloat( st->c, ( ( va[ 0 ] != vb[ 0 ] ) || ( va[ 1 ] != vb[ 1 ] ) || ( va[ 2 ] != vb[ 2 ] ) ) ? 1.0f : 0.0f );
			break;
		}
			
		case OP_NE_S:
		{
			const int sa = readStringIdx( st->a );
			const int sb = readStringIdx( st->b );
			writeFloat( st->c, program->strings[ sa ].s.cmp( program->strings[ sb ].s ) ? 1.0f : 0.0f );
			break;
		}
			
		case OP_NE_E:
			writeFloat( st->c, ( readInt( st->a ) != readInt( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_NE_FNC:
			writeFloat( st->c, ( readInt( st->a ) != readInt( st->b ) ) ? 1.0f : 0.0f );
			break;
			
		case OP_UADD_F :
            writeFloat( st->b, readFloat( st->b ) + readFloat( st->a ) );
            break;
			
		case OP_USUB_F :
            writeFloat( st->b, readFloat( st->b ) - readFloat( st->a ) );
            break;
			
		case OP_UMUL_F :
            writeFloat( st->b, readFloat( st->b ) * readFloat( st->a ) );
            break;
			
		case OP_UDIV_F :
		{
			const float fa = readFloat( st->a );
            if ( fa != 0.0f )
			{
				writeFloat( st->b, readFloat( st->b ) / fa );
			}
            else
			{
				assert( 0 );
				writeFloat( st->b, 0.0f );
			}
            break;
		}
			
		case OP_UOR_F :
			writeFloat( st->b, static_cast<float>( static_cast<int>( readFloat( st->b ) ) | static_cast<int>( readFloat( st->a ) ) ) );
            break;
			
		case OP_UAND_F : 
            writeFloat( st->b, static_cast<float>( static_cast<int>( readFloat( st->b ) ) & static_cast<int>( readFloat( st->a ) ) ) );
            break;
			
		case OP_UINC_F :
            writeFloat( st->a, readFloat( st->a ) + 1.0f );
            break;
			
		case OP_UDEC_F :
            writeFloat( st->a, readFloat( st->a ) - 1.0f );
            break;
			
		case OP_STORE_F:
		case OP_STORE_ENT:
		case OP_STORE_FNC:		// pointers
			writeInt( st->b, readInt( st->a ) );
			break;
			
		case OP_STORE_S:
		{
            if ( st->b == OFS_RETURN )
			{
				// always use a static string for return values so that we
				// don't have to worry about freeing it up
				writeInt( st->b, 0 );
			}
			const int sa = readStringIdx( st->a );
			const int sb = readStringIdx( st->b );
            program->strings[ sb ] = program->strings[ sa ];
			break;
		}
			
		case OP_STORE_V:
		{
			vec3_t va;
			readVec( st->a, va );
			writeVec( st->b, va );
			break;
		}
			
		case OP_STORE_FTOS:
		{
            if ( st->b == OFS_RETURN )
			{
				// always use a static string for return values so that we
				// don't have to worry about freeing it up
				writeInt( st->b, 0 );
			}
			const float fa = readFloat( st->a );
            if ( fa == ( float )( int )fa )
			{
				snprintf( text, sizeof( text ), "%d", ( int )fa );
			}
            else
			{
				snprintf( text, sizeof( text ), "%f", fa );
			}
			const int sb = readStringIdx( st->b );
            program->strings[ sb ].s = text;
			break;
		}
			
		case OP_IFNOT:
			if ( !readInt( st->a ) )
			{
				// offset the instruction_pointer++
				instruction_pointer += st->b - 1;
			}
			break;
			
		case OP_IF:
			if ( readInt( st->a ) )
			{
				// offset the instruction_pointer++
				instruction_pointer += st->b - 1;
			}
			break;
			
		case OP_GOTO:
            // offset the instruction_pointer++
			instruction_pointer += st->a - 1;
			break;
			
		case OP_THREAD:
			newf = resolveFunc( st->a );
			if ( st->b < 0 || st->b > localstack_used )
			{
				RunError( "Execute: invalid thread arg count %d", st->b );
				return;
			}
			
            newThread = Director.CreateThread( newf->s_name );
            newThread->ThreadCall( this, newf, st->b );
			
            // return the thread number to the script
			program->setFloat( OFS_RETURN, static_cast<float>( newThread->ThreadNum() ) );
			program->setFloat( OFS_RETURN + 1, 0.0f );
			program->setFloat( OFS_RETURN + 2, 0.0f );
			
            // pop our parms off the stack
            oldstacktop = localstack_used;
            localstack_used -= st->b;
			if ( localstack_used < 0 )
			{
				RunError( "Execute: locals stack underflow\n" );
			}
			
			CleanupStack( localstack_used, oldstacktop );
			break;
			
		case OP_CALL:
			newf = resolveFunc( st->a );
			if ( newf->first_statement < 0 )
			{
				// negative statements are events
				if ( st->b < 0 || st->b > localstack_used )
				{
					RunError( "Execute: invalid call arg count %d", st->b );
					return;
				}
				if ( ValidEvent( newf->eventnum ) )
				{
					ev = EventForFunction( newf, st->b );
					ProcessEvent( ev );
					
					if ( scr_printeventcalls->integer )
						gi.Printf( "event call - %s\n", ev->getName() );
				}
				
				// pop our parms off the stack
				oldstacktop = localstack_used;
				localstack_used -= st->b;
				if ( localstack_used < 0 )
				{
					RunError( "Execute: locals stack underflow\n" );
				}
				
				CleanupStack( localstack_used, oldstacktop );
				break;
			}
			
			instruction_pointer = EnterFunction( newf );
			break;
			
		case OP_OCALL:
			newf = resolveFunc( st->a );
			assert( newf->first_statement < 0 );
			if ( st->c < 0 || st->c > localstack_used )
			{
				RunError( "Execute: invalid ocall arg count %d", st->c );
				return;
			}
			
            if ( ( st->b >= RESERVED_OFS ) && ( st->b < OFS_END ) )
			{
				switch( st->b )
				{
				case OFS_CAM :
					obj = &CameraMan;
					break;
					
				default :
					obj = NULL;  // shutup compiler
					RunError( "Execute: Invalid object call\n" );
					break;
				}
				
				if ( obj->ValidEvent( newf->eventnum ) )
				{
					ev = EventForFunction( newf, st->c );
					obj->ProcessEvent( ev );
					
					if ( scr_printeventcalls->integer )
						gi.Printf( "event call - %s\n", ev->getName() );
				}
			}
			else
			{
				const int entRef = readInt( st->b );
				if ( entRef > 0 )
				{
					ent = G_GetEntity( entRef - 1 );
					if ( ent && ent->ValidEvent( newf->eventnum ) )
					{
						if ( !updateList.ObjectInList( ent->entnum ) )
						{
							updateList.AddObject( ent->entnum );
							
							// Tell the object that we're about to send it some orders
							ent->ProcessEvent( EV_ScriptSlave_NewOrders );
						}
						
						ev = EventForFunction( newf, st->c );
						ent->ProcessEvent( ev );
						
						if ( scr_printeventcalls->integer )							
							gi.Printf( "event call - %s.%s\n", ent->targetname.c_str(), ev->getName() );
					}
				}
				else if ( entRef < 0 )
				{
					list = world->GetTargetList( -entRef );
					
					if ( !list )
					{
						NullEntityError( st );
					}
					
					if ( list )
					{
						n = list->list.NumObjects();
						
						if ( !n )
						{
							NullEntityError( st );
						}
						
						if ( n )
						{
							ev = EventForFunction( newf, st->c );
							for( i = 1; i < n; i++ ) 
							{
								ent = list->list.ObjectAt( i );
								if ( ent->ValidEvent( newf->eventnum ) )
								{
									if ( !updateList.ObjectInList( ent->entnum ) )
									{
										updateList.AddObject( ent->entnum );
										
										// Tell the object that we're about to send it some orders
										ent->ProcessEvent( EV_ScriptSlave_NewOrders );
									}
									
									ent->ProcessEvent( new Event( ev ) );
									
									if ( scr_printeventcalls->integer )										
										gi.Printf( "event call - %s.%s\n", ent->targetname.c_str(), ev->getName() );
								}
								else
								{
									ev->Error( "Entity '%s'(%d) cannot process event %s\n", 
										ent->targetname.c_str(), ent->entnum, ev->getName() );
								}
							}
							
							ent = list->list.ObjectAt( i );
							if ( ent->ValidEvent( newf->eventnum ) )
							{
								if ( !updateList.ObjectInList( ent->entnum ) )
								{
									updateList.AddObject( ent->entnum );
									
									// Tell the object that we're about to send it some orders
									ent->ProcessEvent( EV_ScriptSlave_NewOrders );
								}
								
								ent->ProcessEvent( ev );
								
								if ( scr_printeventcalls->integer )
									gi.Printf( "event call - %s.%s\n", ent->targetname.c_str(), ev->getName() );
							}
							else
							{
								ev->Error( "Entity '%s'(%d) cannot process event %s\n", 
									ent->targetname.c_str(), ent->entnum, ev->getName() );
								delete ev;
							}
						}
					}
				}
				else
				{
					NullEntityError( st );
				}
			}
			
            // pop our parms off the stack
            oldstacktop = localstack_used;
            localstack_used -= st->c;
			if ( localstack_used < 0 )
			{
				RunError( "Execute: locals stack underflow\n" );
			}
			
			CleanupStack( localstack_used, oldstacktop );
            break;
			
		case OP_PUSH_F :
			if ( localstack_used >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: locals stack overflow\n" );
			}

			localstack_type[ localstack_used ] = ev_float;
			localstack[ localstack_used++ ] = readInt( st->a );
			break;
			 
		case OP_PUSH_FTOS :
		{
			if ( localstack_used >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: locals stack overflow\n" );
			}

			const float fa = readFloat( st->a );
			if ( fa == ( float )( int )fa )
			{
				snprintf( text, sizeof( text ), "%d", ( int )fa );
			}
			else
			{
				snprintf( text, sizeof( text ), "%f", fa );
			}
			localstack_type[ localstack_used ] = ev_string;
			stridx = program->AllocString();
			program->strings[ stridx ].s = text;
			localstack[ localstack_used++ ] = ( int )stridx;
			break;
		}
			 
		case OP_PUSH_ENT :
			if ( localstack_used >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: locals stack overflow\n" );
			}

			localstack_type[ localstack_used ] = ev_entity;
			localstack[ localstack_used++ ] = readInt( st->a );
			break;
			 
		case OP_PUSH_FNC :
			if ( localstack_used >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: locals stack overflow\n" );
			}

			localstack_type[ localstack_used ] = ev_function;
			localstack[ localstack_used++ ] = readInt( st->a );
			break;
			 
		case OP_PUSH_S :
		{
			if ( localstack_used >= LOCALSTACK_SIZE )
			{
				RunError( "Execute: locals stack overflow\n" );
			}

			const int sa = readStringIdx( st->a );
			localstack_type[ localstack_used ] = ev_string;
			stridx = program->AllocString();
			program->strings[ stridx ].s = program->strings[ sa ].s;
			localstack[ localstack_used++ ] = ( int )stridx;
			break;
		}
			 
		case OP_PUSH_V :
			if ( localstack_used + 3 > LOCALSTACK_SIZE )
			{
				RunError( "Execute: locals stack overflow\n" );
			}

			localstack_type[ localstack_used ] = ev_float;
			localstack[ localstack_used++ ] = readInt( st->a, 0 );

			localstack_type[ localstack_used ] = ev_float;
			localstack[ localstack_used++ ] = readInt( st->a, 1 );

			localstack_type[ localstack_used ] = ev_float;
			localstack[ localstack_used++ ] = readInt( st->a, 2 );
			break;
			 
		case OP_DONE:
		case OP_RETURN:
			if ( st->a < 0 )
			{
				const int srcIdx = localstack_base - st->a;
				if ( srcIdx < 0 || srcIdx >= LOCALSTACK_SIZE )
				{
					RunError( "Execute: return localstack out of bounds (%d)", srcIdx );
					return;
				}
				if ( localstack_type[ srcIdx ] == ev_string )
				{
					// always use a static string for return values so that we
					// don't have to worry about freeing it up
					program->setInteger( OFS_RETURN, 0 );
				}
				else
				{
					if ( srcIdx + 2 >= LOCALSTACK_SIZE )
					{
						RunError( "Execute: return vector localstack out of bounds (%d)", srcIdx );
						return;
					}
					// Copy raw 32-bit values via bit_cast-clean setter to preserve int/float bits.
					program->setInteger( OFS_RETURN + 0, localstack[ srcIdx + 0 ] );
					program->setInteger( OFS_RETURN + 1, localstack[ srcIdx + 1 ] );
					program->setInteger( OFS_RETURN + 2, localstack[ srcIdx + 2 ] );
				}
			}
			else if ( st->a != 0 )
			{
				if ( st->a + 2 >= MAX_REGS )
				{
					RunError( "Execute: return pr_globals out of bounds (%d)", st->a );
					return;
				}
				program->setInteger( OFS_RETURN + 0, program->getInteger( st->a + 0 ) );
				program->setInteger( OFS_RETURN + 1, program->getInteger( st->a + 1 ) );
				program->setInteger( OFS_RETURN + 2, program->getInteger( st->a + 2 ) );
			}
			 
			instruction_pointer = LeaveFunction();
			if ( pr_depth == exitdepth )
			{
				// all done
				DoMove();
				Director.NotifyOtherThreads( threadNum );
				PostEvent( EV_Remove, 0.0f );
				doneProcessing = true;
				threadDying = true;
			}
			break;
			 
		default:
			RunError( "Bad opcode %i", st->op );
		}
	}
}

void Interpreter::Reset( void )
{
	CleanupStack( 0, localstack_used );
	
	pr_depth = 0;
	localstack_used = 0;
	localstack_base = 0;
	pr_trace = false;
	
	pr_xfunction = NULL;
	pr_xstatement = -1;
	
	threadDying			= false;
	doneProcessing		= true;
	
	memset( localstack, 0, sizeof( localstack ) );
	memset( pr_stack, 0, sizeof( pr_stack ) );
}

Interpreter::Interpreter()
{
	localstack_used = 0;	// these need to be here for cleaupStack
	localstack_base = 0;
	threadNum = 0;
	program = &::program;
	Reset();
}

Interpreter::~Interpreter()
{
	Director.NotifyOtherThreads( threadNum );
	Director.RemoveThread( threadNum );
	
	CleanupStack( 0, localstack_used );
}

qboolean Interpreter::labelExists( const char *label )
{
	func_t func;
	
	func = program->findFunction( label );
	if ( func < 0 || ( func >= program->numfunctions ) )
	{
		return false;
	}
	
	return true;
}

qboolean Interpreter::Goto( const char *label )
{
	func_t func;
	
	func = program->findFunction( label );
	if ( ( func < 0 ) || ( func >= program->numfunctions ) )
	{
		gi.WDPrintf( "Can't find function '%s' in program\n", label );
		return false;
	}
	
	instruction_pointer = EnterFunction( &program->functions[ func ] );
	
	CancelEventsOfType( EV_ScriptThread_Execute );
	PostEvent( EV_ScriptThread_Execute, 0.0f );
	
	return true;
}

qboolean Interpreter::Setup( int num, const char *label )
{
	Reset();
	
	threadNum = num;
	threadName = label;
	
	return Goto( label );
}
