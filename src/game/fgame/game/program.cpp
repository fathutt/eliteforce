//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/program.cpp                                $
// $Revision:: 23                                                             $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 1999 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
// 
//
// DESCRIPTION:
// 

#include <bit>
#include "src/core/dfscript.h"
#include "_pch_cpp.h"
#include "program.h"
#include "compiler.h"

namespace {
static_assert( sizeof( float ) == sizeof( int ) );
static_assert( sizeof( func_t ) == sizeof( int ) );

inline bool CheckProgramRegOffset( const char *fn, int offset, int slots = 1 )
{
	if ( offset < 0 || offset + slots > MAX_REGS )
	{
		gi.Error( ERR_DROP, "Program::%s: register offset %d (slots=%d) out of range [0, %d)",
			fn, offset, slots, MAX_REGS );
		return false;
	}
	return true;
}
}

void type_t::Archive( Archiver &arc )
{
	int i;

	Class::Archive( arc );

	ArchiveEnum( type, etype_t );

	if ( arc.Loading() )
	{
		bool onList = false;

		arc.ArchiveBool( &onList );
		if ( !arc.NoErrors() )
		{
			return;
		}

		if ( !onList )
		{
			def = new def_t;
			arc.ArchiveObject( ( Class * )def );
		}
		else
		{
			arc.ArchiveObjectPointer( ( Class ** )&def );
		}
	}
	else
	{
		bool onList = def ? def->_onDefList : true;
		arc.ArchiveBool( &onList );

		if ( !onList )
		{
			arc.ArchiveObject( ( Class * )def );
		}
		else
		{
			arc.ArchiveObjectPointer( ( Class ** )&def );
		}
	}

	arc.ArchiveObjectPointer( ( Class ** )&aux_type );

	arc.ArchiveInteger( &num_parms );
	arc.ArchiveInteger( &min_parms );
	if ( !arc.NoErrors() )
	{
		return;
	}
	if ( num_parms < -1 || num_parms > MAX_PARMS )
	{
		arc.FileError( "type_t::Archive: invalid num_parms %d.", num_parms );
		num_parms = 0;
		return;
	}

	for ( i = 0; i < num_parms; i++ )
		arc.ArchiveObjectPointer( ( Class ** )&parm_types[i] );
}


void def_t::Archive( Archiver &arc )
{
	Class::Archive( arc );

	arc.ArchiveObjectPointer( ( Class ** )&type );
	arc.ArchiveString( &name );
//	arc.ArchiveObjectPointer( ( Class ** )&next );
	arc.ArchiveInteger( &ofs );
	arc.ArchiveInteger( &localofs );
	arc.ArchiveObjectPointer( ( Class ** )&scope );
	arc.ArchiveInteger( &initialized );
	arc.ArchiveBool( &caseSensitive );

	arc.ArchiveBool( &_onDefList );
	//arc.ArchiveObjectPointer( ( Class ** )&type );
}

void dfunction_t::Archive( Archiver &arc )
{
	Class::Archive( arc );

	arc.ArchiveInteger( &eventnum );
	arc.ArchiveInteger( &first_statement );
	arc.ArchiveInteger( &parm_start );
	arc.ArchiveInteger( &parm_total );
	arc.ArchiveInteger( &locals );

	arc.ArchiveInteger( &profile );

	arc.ArchiveString( &s_name );
	arc.ArchiveString( &s_file );

	arc.ArchiveInteger( &numparms );
	arc.ArchiveInteger( &minparms );
	if ( !arc.NoErrors() )
	{
		return;
	}
	if ( arc.Loading() )
	{
		if ( numparms < 0 || numparms > MAX_PARMS )
		{
			arc.FileError( "dfunction_t::Archive: invalid numparms %d.", numparms );
			numparms = 0;
			return;
		}
		if ( parm_total < 0 || parm_total > LOCALSTACK_SIZE || locals < 0 || locals > LOCALSTACK_SIZE ||
			( first_statement >= 0 && locals < parm_total ) )
		{
			arc.FileError( "dfunction_t::Archive: invalid parm_total=%d locals=%d.", parm_total, locals );
			parm_total = 0;
			locals = 0;
			return;
		}
		memset( &parm_size, 0, sizeof( parm_size[0] ) * MAX_PARMS );
		memset( &parm_type, 0, sizeof( parm_type[0] ) * MAX_PARMS );
	}

	for ( int i = 0; i < numparms; i++ )
		arc.ArchiveByte( &parm_size[i] );
	for ( int i = 0; i < numparms; i++ )
		arc.ArchiveByte( &parm_type[i] );
}

// These two pointers are dummy pointers for load/save games.  They MUST stay global because of how
//   loadgames change the pointer at a later time, hence if they are on the stack it will corrupt the stack.

//type_t *forceTypeSave;
//def_t *forceDefSave;

void Program::Archive( Archiver &arc )
{
	int i, num;
	type_t *curtype, *newtype;
	def_t *curdef, *newdef;

	Class::Archive( arc );

	/* // Force all of the defs to have indexes

	forceDefSave = &def_void;
	arc.ArchiveObjectPointer( ( Class ** )&forceDefSave );
	forceDefSave = &def_string;
	arc.ArchiveObjectPointer( ( Class ** )&forceDefSave );
	forceDefSave = &def_float;
	arc.ArchiveObjectPointer( ( Class ** )&forceDefSave );
	forceDefSave = &def_vector;
	arc.ArchiveObjectPointer( ( Class ** )&forceDefSave );
	forceDefSave = &def_entity;
	arc.ArchiveObjectPointer( ( Class ** )&forceDefSave );
	forceDefSave = &def_function;
	arc.ArchiveObjectPointer( ( Class ** )&forceDefSave );

	// Force all of the types to have indexes

	forceTypeSave = &type_void;
	arc.ArchiveObjectPointer( ( Class ** )&forceTypeSave );
	forceTypeSave = &type_string;
	arc.ArchiveObjectPointer( ( Class ** )&forceTypeSave );
	forceTypeSave = &type_float;
	arc.ArchiveObjectPointer( ( Class ** )&forceTypeSave );
	forceTypeSave = &type_vector;
	arc.ArchiveObjectPointer( ( Class ** )&forceTypeSave );
	forceTypeSave = &type_entity;
	arc.ArchiveObjectPointer( ( Class ** )&forceTypeSave );
	forceTypeSave = &type_function;
	arc.ArchiveObjectPointer( ( Class ** )&forceTypeSave ); */

	// NOTE: must archive global data for pointer fixups
	arc.ArchiveObject( &def_void );
	arc.ArchiveObject( &def_string );
	arc.ArchiveObject( &def_float );
	arc.ArchiveObject( &def_vector );
	arc.ArchiveObject( &def_entity );
	arc.ArchiveObject( &def_function );

	arc.ArchiveObject( &def_ret );
	arc.ArchiveObject( &junkdef );

	arc.ArchiveObject( &type_void );
	arc.ArchiveObject( &type_string );
	arc.ArchiveObject( &type_float );
	arc.ArchiveObject( &type_vector );
	arc.ArchiveObject( &type_entity );
	arc.ArchiveObject( &type_function );

	arc.ArchiveInteger( &numpr_globals );
	if ( !arc.NoErrors() )
	{
		return;
	}
	if ( numpr_globals < 0 || numpr_globals > MAX_REGS )
	{
		arc.FileError( "Program::Archive: invalid numpr_globals %d.", numpr_globals );
		numpr_globals = 0;
		return;
	}

	if ( arc.Loading() )
	{
		memset( pr_globals, 0, sizeof( pr_globals[0] ) * MAX_REGS );
	}

	for ( i = 0; i < numpr_globals; i++ )
	{
		arc.ArchiveFloat( &pr_globals[i] );
	}

	arc.ArchiveInteger( &locals_start );
	arc.ArchiveInteger( &locals_end );

	int numStrings = (int)strings.size();
	arc.ArchiveInteger( &numStrings );
	if ( !arc.NoErrors() )
	{
		return;
	}
	if ( arc.Loading() )
	{
		if ( numStrings < 0 || numStrings > 1000000 )
		{
			arc.FileError( "Program::Archive: invalid numStrings %d.", numStrings );
			return;
		}
		strings.assign( (size_t)(std::max)( numStrings, MAX_STRINGS ), localstr_t() );
	}
	for ( i = 0; i < numStrings; i++ ) 
	{
		if ( !arc.NoErrors() )
		{
			return;
		}
		arc.ArchiveBool( &strings[i].inuse );

		if ( strings[i].inuse )
		{
			arc.ArchiveString( &strings[i].s );
		}
		else
		{
			strings[i].s = "";
		}
	}

	arc.ArchiveInteger( &numstatements );
	if ( !arc.NoErrors() )
	{
		return;
	}
	if ( numstatements < 0 || numstatements > MAX_STATEMENTS )
	{
		arc.FileError( "Program::Archive: invalid numstatements %d.", numstatements );
		numstatements = 0;
		return;
	}
	if ( statements.size() < (size_t)MAX_STATEMENTS )
	{
		statements.resize( MAX_STATEMENTS );
	}
	for ( i = 0; i < numstatements; i++ )
	{
		arc.ArchiveUnsignedShort( &statements[i].op );
		arc.ArchiveShort( &statements[i].a );
		arc.ArchiveShort( &statements[i].b );
		arc.ArchiveShort( &statements[i].c );
		arc.ArchiveUnsignedShort( &statements[i].linenumber );
		arc.ArchiveUnsignedShort( &statements[i].file );
	}

	arc.ArchiveInteger( &numfunctions );
	if ( !arc.NoErrors() )
	{
		return;
	}
	if ( arc.Loading() )
	{
		if ( numfunctions < 0 || numfunctions > 100000 )
		{
			arc.FileError( "Program::Archive: invalid numfunctions %d.", numfunctions );
			numfunctions = 0;
			return;
		}
		functions.resize( (size_t)(std::max)( numfunctions, 1 ) );
	}
	for ( i = 0; i < numfunctions; i++ )
	{
		if ( !arc.NoErrors() )
		{
			return;
		}
		arc.ArchiveObject( ( Class * )&functions[i] );
	}

	// archive types
	if ( arc.Saving() ) 
	{
		for ( curtype = types, num = 0; curtype; curtype = curtype->next )
		{
			num++;
		}

		// Don't count type_function

		num--;
	}

	arc.ArchiveInteger( &num );
	if ( !arc.NoErrors() )
	{
		return;
	}

	if ( arc.Saving() ) 
	{
		for ( curtype = types; curtype; curtype = curtype->next )
		{
			// Skip type_function (we archive it seperately above)

			if ( curtype == &type_function )
				continue;

			arc.ArchiveObject( ( Class * )curtype );
		}
	}
	else 
	{
		if ( num < 0 || num > 1000000 )
		{
			arc.FileError( "Program::Archive: invalid type count %d.", num );
			return;
		}
		curtype = types;

		for ( i = 0; i < num; i++ ) 
		{
			if ( !arc.NoErrors() )
			{
				return;
			}
			newtype = new type_t;
			arc.ArchiveObject( ( Class * )newtype );
			newtype->next = NULL;

			curtype->next = newtype;
			curtype = newtype;
		}
	}

	// archive defs
	if ( arc.Saving() ) {
		for ( curdef = def_head.next, num = 0; curdef; curdef = curdef->next )
			num++;
	}

	arc.ArchiveInteger( &num );
	if ( !arc.NoErrors() )
	{
		return;
	}

	if ( arc.Saving() ) {
		for ( curdef = def_head.next; curdef; curdef = curdef->next )
			arc.ArchiveObject( ( Class * )curdef );
	}
	else {
		if ( num < 0 || num > 1000000 )
		{
			arc.FileError( "Program::Archive: invalid def count %d.", num );
			return;
		}
		def_tail = &def_head;
		curdef = def_tail;

		for ( i = 0; i < num; i++ ) {
			if ( !arc.NoErrors() )
			{
				return;
			}
			newdef = new def_t;
			arc.ArchiveObject( ( Class * )newdef );
			newdef->next = NULL;

			curdef->next = newdef;
			curdef = newdef;
		}
	}

	arc.ArchiveInteger( &pr_error_count );

	filenames.Archive( arc );
	arc.ArchiveString( &s_file );

	if ( arc.Loading() )
	{
		memset( pr_global_defs, 0, sizeof( pr_global_defs ) );
	}

	for ( i = 0; i < numpr_globals; i++ )
	{
		arc.ArchiveObjectPointer( ( Class ** )&pr_global_defs[i] );
	}
}

CLASS_DECLARATION( Class, dfunction_t, NULL )
{
	{ NULL, NULL }
};

CLASS_DECLARATION( Class, type_t, NULL )
{
	{ NULL, NULL }
};

CLASS_DECLARATION( Class, def_t, NULL )
{
	{ NULL, NULL }
};

CLASS_DECLARATION( Class, Program, NULL )
{
	{ NULL, NULL }
};

// defined as a str so that it is only allocated once
const str complextypestring( "COMPLEX TYPE" );
const str emptystring;
const str resultstring( "<RESULT>" );
const str immediatestring( "IMMEDIATE" );

def_t::def_t()
{
	type        = NULL;
	next        = NULL;
	ofs         = 0;
	localofs    = 0;
	scope       = NULL;
	initialized = false;
	caseSensitive = true;
	_onDefList  = false;
}

/*
============
FindType

Returns a preexisting complex type that matches the parm, or allocates
a new one and copies it out.
============
*/
type_t *Program::FindType( const type_t *type )
{
	def_t	   *def;
	type_t	*check;
	int		i;
	
	for( check = types; check != NULL; check = check->next )
	   {
		if ( ( check->type != type->type ) || ( check->aux_type != type->aux_type ) )
		{
			continue;
		}
		
		if ( check->min_parms == -1 )
		{
			// non-event functions
			if ( check->num_parms != type->num_parms )
            {
				continue;
            }
		}
		else
		{
			// event functions
			if ( ( check->min_parms != type->min_parms ) || ( check->num_parms != type->num_parms ) )
            {
				continue;
            }
		}
		
		for( i = 0; i < type->num_parms; i++ )
		{
			if ( check->parm_types[ i ] != type->parm_types[ i ] )
            {
				break;
            }
		}
		
		if ( i == type->num_parms )
		{
			return check;
		}
	   }
	
	// allocate a new one
	check = new type_t;	
	*check = *type;
	check->next = types;
	types = check;
	
	// allocate a generic def for the type, so fields can reference it
	def = new def_t;
	def->name = complextypestring;
	def->type = check;
	def->_onDefList = false;
	check->def = def;
	
	return check;
}

/*
============
GetDef

If type is NULL, it will match any type
If allocate is true, a new def will be allocated if it can't be found
============
*/
def_t *Program::GetDef( type_t *type, const char *name, def_t *scope, bool allocate, Lexer *lex )
{
	def_t	*def;
	char  element[ MAX_NAME ];
	
	// see if the name is already in use
	for( def = def_head.next; def; def = def->next )
	{
		if ( ( !def->caseSensitive && ( stricmp( def->name, name ) == 0 ) ) || ( strcmp( def->name, name ) == 0 ) )
		{
			if ( def->scope && ( def->scope != scope ) )
            {
				// in a different function
				continue;
            }
			
			if ( type && ( def->type != type ) && lex )
            {
				lex->ParseError( "Type mismatch on redeclaration of %s", name );
            }
			
			return def;
		}
	}
	
	if ( !allocate )
	{
		return NULL;
	}
	
	// allocate a new def
	def = new def_t;
	
	def->next = NULL;
	def_tail->next = def;
	def_tail = def;

	def->_onDefList = true;
	
	def->name = name;
	def->type = type;
	
	def->scope = scope;
	
	def->ofs = numpr_globals;
	if ( scope )
	{
		// since we don't know how many local variables there are,
		// we have to have them go backwards on the stack
		def->localofs = -( numpr_globals - locals_start ) - 1;
	}
	else
	{
		def->localofs = def->ofs;
	}
	
	pr_global_defs[ numpr_globals ] = def;
	
	//
	// make automatic defs for the vectors elements
	// .origin can be accessed as .origin_x, .origin_y, and .origin_z
	//
	if ( type->type == ev_vector )
	   {
		snprintf( element, sizeof( element ), "%s_x", name );
		GetDef( &type_float, element, scope, true, lex );
		
		snprintf( element, sizeof( element ), "%s_y", name );
		GetDef( &type_float, element, scope, true, lex );
		
		snprintf( element, sizeof( element ), "%s_z", name );
		GetDef( &type_float, element, scope, true, lex  );
	   }
	else
	{
		numpr_globals += type_size[ type->type ];
	}
	
	return def;
}

void Program::CreateDefForEvent( Event *ev )
{
	type_t	   newtype;
	type_t	   *type;
	const char  *name;
	def_t		   *def;
	EventArgDef *arg;
	int         num;
	int         i;
	dfunction_t	*df;
	qboolean    hitoptional;
	
	num = ev->getNumArgDefs();
	if ( num > MAX_PARMS )
	{
		gi.WDPrintf( "Event '%s' has too many arguments for function call.\n", ev->getName() );
		return;
	}
	
	if ( (size_t)numfunctions >= functions.size() )
	{
		functions.resize( (size_t)numfunctions + 1 );
	}
	
	df = &functions[ numfunctions ];
	df->parm_total = 0;
	df->parm_start = numpr_globals;	
	
	newtype.type = ev_function;
	
	// set the return type
	arg = ev->getReturnType();
	if ( arg )
	{
		switch( arg->getType() )
		{
		case IS_STRING :
            newtype.aux_type = &type_string;
            break;
			
		case IS_VECTOR :
            newtype.aux_type = &type_vector;
            break;
			
		case IS_ENTITY :
            newtype.aux_type = &type_entity;
            break;
			
		case IS_BOOLEAN :
		case IS_INTEGER :
		case IS_FLOAT :
		default:
            newtype.aux_type = &type_float;
            break;
		}
	}
	else
	{
		newtype.aux_type = &type_void;
	}
	
	newtype.num_parms = 0;
	newtype.min_parms = 0;
	hitoptional = false;
	for( i = 1; i <= num; i++ )
	{
		arg = ev->getArgDef( i );
		
		if ( !hitoptional )
		{
			hitoptional = arg->isOptional();
			if ( !hitoptional )
            {
				newtype.min_parms++;
            }
		}
		
		switch( arg->getType() )
		{
		case IS_STRING :
            type = &type_string;
            break;
			
		case IS_VECTOR :
            type = &type_vector;
            break;
			
		case IS_ENTITY :
            type = &type_entity;
            break;
			
		case IS_BOOLEAN :
		case IS_INTEGER :
		case IS_FLOAT :
		default:
            type = &type_float;
            break;
		}
		
		df->parm_total += type_size[ type->type ];
		df->parm_size[ newtype.num_parms ] = type_size[ type->type ];
		df->parm_type[ newtype.num_parms ] = type->type;      
		newtype.parm_types[ newtype.num_parms ] = type;
		newtype.num_parms++;
	}
	
	type = FindType( &newtype );
	name = ev->getName();
	def = GetDef( type, name, NULL, true, NULL );
	def->initialized = 1;
	def->caseSensitive = false;
	
	setFunction( def->ofs, numfunctions );
	
	// fill in the dfunction
	df->eventnum         = int( *ev );
	df->first_statement  = -1;
	df->s_name           = def->name;
	df->s_file           = s_file;
	df->numparms         = def->type->num_parms;
	df->minparms         = def->type->min_parms;
	df->locals           = 0;
	
	numfunctions++;
}

void Program::CreateEventDefs( void )
{
	int num;
	int i;
	
	num = Event::NumEventDefs();
	for( i = 1; i <= num; i++ )
	{
		CreateDefForEvent( Event::GetEventDef( i ) );
	}
}

/*
============
CopyString

returns an offset from the string heap
============
*/
int Program::CopyString( const char *str )
{
	int idx;
	
	idx = AllocString();
	
	if ( str )
	{
		strings[ idx ].s = str;
	}
	else
	{
		strings[ idx ].s = emptystring;
	}
	
	return idx;
}

/*
============
AllocString

returns an unused string index
============
*/
int Program::AllocString()
{
	int i;
	const int n = (int)strings.size();

	for ( i = 0; i < n; i++ )
	{
		if ( !strings[i].inuse ) {
			strings[i].inuse = true;
			strings[i].s.CapLength( 0 );
			return i;
		}
	}

	// Grow dynamically so large stitched episode scripts never hit a 4096 cap (REF-02).
	const int newIdx = n;
	strings.resize( (size_t)n + 1024u );
	strings[newIdx].inuse = true;
	strings[newIdx].s.CapLength( 0 );
	return newIdx;
}

/*
============
FreeString
============
*/
void Program::FreeString( int idx )
{
	assert( ( idx > 0 ) && ( idx < (int)strings.size() ) );
	assert( strings[idx].inuse );

	strings[idx].inuse = false;
	strings[idx].s.CapLength( 0 );
}

/*
============
CountStrings
============
*/
int Program::CountUsedStrings()
{
	int i, count = 0;
	const int n = (int)strings.size();

	for ( i = 0; i < n; i++ ) {
		if ( strings[i].inuse )
			count++;
	}

	return count;
}

/*
==============
BeginCompilation

called before compiling a batch of files, clears the pr struct
==============
*/
void Program::BeginCompilation( void )
{
	int i;
	
	numpr_globals = RESERVED_OFS;
	locals_end = numpr_globals;
	locals_start = numpr_globals;
	
	if ( statements.size() < (size_t)MAX_STATEMENTS ) {
		statements.resize( MAX_STATEMENTS );
	}
	numstatements = 0;
	if ( functions.empty() ) {
		functions.resize( 1 );
	}
	numfunctions = 1;
	
	if ( strings.size() < (size_t)MAX_STRINGS ) {
		strings.resize( MAX_STRINGS );
	}
	for ( i = 0; i < (int)strings.size(); i++ ) {
		strings[i].inuse = false;
		strings[i].s.CapLength( 0 );
	}
	strings[0].inuse = true;	// used as NULL
	strings[1].inuse = true;	// always used as the return string
	
	def_tail = &def_head;
	
	for( i = 0; i < RESERVED_OFS; i++ )
	{
		pr_global_defs[ i ] = &def_void;
	}
	
	// link the function type in so state forward declarations match proper type
	types = &type_function;
	type_function.next = NULL;
	
	pr_error_count = 0;
	
	// define any predefined objects
	GetDef( &type_void, "cam", NULL, true, NULL );
}

/*
==============
FinishCompilation

called after all files are compiled to check for errors
Returns false if errors were detected.
==============
*/
bool Program::FinishCompilation( void )
{
	def_t	*d;
	bool  errors;
	
	errors = false;
	
	// check to make sure all functions prototyped have code
	for( d = def_head.next; d; d = d->next )
	   {
		if ( ( d->type->type == ev_function ) && !d->scope )
		{
			// function parms are ok
			if (!d->initialized)
			{
				gi.WPrintf( "function %s was not defined\n", d->name.c_str() );
				errors = true;
			}
		}
	   }
	
	// also bail if there were ANY errors; the above block may be unneccessary with this in place.
	if( program.pr_error_count > 0 )
	{
		errors = true;
	}
	
	return !errors;
}

void Program::Compile( const char *filename )
{
	char *src;
	Compiler compiler( *this );
	int filenum;
	
	str oldfile( s_file );
	
	s_file = filename;
	if ( gi.FS_ReadFile( filename, ( void ** )&src, true ) < 0 )
	{
		s_file = oldfile;
		gi.WPrintf( "***\n***\n***\n*** Couldn't load %s\n***\n***\n***\n", filename );
		throw "Error";
	}
	
	const char *compileSrc = src;
	const size_t srcLen = strlen( src );
	if ( srcLen >= 8 && strncmp( src, "@version", 8 ) == 0 )
	{
		dfscript::File hdr;
		std::string dfErr;
		if ( !dfscript::Parse( src, srcLen, filename, hdr, dfErr ) )
		{
			s_file = oldfile;
			gi.FS_FreeFile( src );
			gi.WPrintf( "dfscript header error in %s: %s\n", filename, dfErr.c_str() );
			throw "Error";
		}
		if ( hdr.kind == dfscript::Kind::Script && hdr.bodyOffset <= srcLen )
			compileSrc = src + hdr.bodyOffset;
	}

	filenum = filenames.AddObject( s_file );
	if ( !compiler.CompileFile( compileSrc, filenum ) )
	{
		s_file = oldfile;
		gi.FS_FreeFile( src );
		gi.WPrintf( "Compile failed.\n" );
		throw "Error";
   	}
	
	gi.FS_FreeFile( src );
	s_file = oldfile;
}

void Program::Load( const char *filename )
{
	FreeData();
	
	BeginCompilation();
	CreateEventDefs();
	
	try
	{
		Compile( filename );
	}
	
	catch( ... )
	{
	};
	
	if ( !FinishCompilation() )
	{
		gi.Error( ERR_DROP, "Compile failed." );
	}
}

func_t Program::findFunction( const char *name )
{
	int i;
	
	assert( name );
	
	for( i = 0; i < numfunctions; i++ )
	{
		if ( !functions[ i ].s_name.cmp( name ) )
		{
			return i;
		}
	}
	
	return -1;
}

void Program::FreeData( void )
{
	type_t   *curtype;
	type_t   *prevtype;
	def_t    *curdef;
	def_t    *prevdef;
	int      i;
	
	for( curtype = types; curtype != &type_function; curtype = prevtype )
	{
		prevtype = curtype->next;
		delete curtype->def;
		delete curtype;
	}
	
	// link the function type in so state forward declarations match proper type
	types = &type_function;
	type_function.next = NULL;
	
	for( curdef = def_head.next; curdef != NULL; curdef = prevdef )
	{
		prevdef = curdef->next;
		delete curdef;
	}
	
	def_head.next = NULL;
	def_tail = NULL;
	
	// cause all our strings to share their data
	for( i = 0; i < (int)strings.size(); i++ ) {
		strings[ i ].inuse = false;
		strings[ i ].s = emptystring;
	}
	if ( !strings.empty() ) {
		strings[0].inuse = true;	// always used as return string
	}
	
	memset( pr_global_defs, 0, sizeof( pr_global_defs ) );
	memset( pr_globals, 0, sizeof( pr_globals ) );
	numpr_globals = 0;
	
	locals_start = 0;
	locals_end = 0;
	
	if ( !statements.empty() ) {
		memset( statements.data(), 0, sizeof( statements[0] ) * statements.size() );
	}
	numstatements = 0;
	
	for( i = 0; i < (int)functions.size(); i++ )
	{
		functions[ i ].eventnum = 0;
		functions[ i ].first_statement = 0;
		functions[ i ].parm_start = 0;
		functions[ i ].parm_total = 0;
		functions[ i ].locals = 0;
		functions[ i ].profile = 0;
		
		functions[ i ].s_name = emptystring;
		functions[ i ].s_file = emptystring;
		
		functions[ i ].numparms = 0;
		functions[ i ].minparms = 0;
		
		memset( functions[ i ].parm_size, 0, sizeof( functions[ i ].parm_size ) );
		memset( functions[ i ].parm_type, 0, sizeof( functions[ i ].parm_type ) );
	}
	
	numfunctions = 1;
	
	pr_error_count = 0;
	s_file = emptystring;
}

Program::Program()
	: strings( MAX_STRINGS )
	, statements( MAX_STATEMENTS )
	, functions( MAX_FUNCTIONS )
{
	int i;
	str tempstring( "temp" );
	
	def_void.type = &type_void;
	def_void.name = tempstring;
	
	def_string.type = &type_string;
	def_string.name = tempstring;
	
	def_float.type = &type_float;
	def_float.name = tempstring;
	
	def_vector.type = &type_vector;
	def_vector.name = tempstring;
	
	def_entity.type = &type_entity;
	def_entity.name = tempstring;
	
	def_function.type = &type_function;
	def_function.name = tempstring;
	
	def_tail = NULL;
	
	// link the function type in so state forward declarations match proper type
	types = &type_function;
	type_function.next = NULL;
	
	// cause all our strings to share their data
	for( i = 0; i < (int)strings.size(); i++ ) {
		strings[ i ].inuse = false;
		strings[ i ].s = "";
	}
	strings[0].inuse = true;	// always used as return string
	
	filenames.FreeObjectList();
	
	numpr_globals = 0;
	numstatements = 0;
	numfunctions  = 1;
	
	locals_start = 0;
	locals_end   = 0;
	
	pr_error_count = 0;
}

Program::~Program()
{
	FreeData();
}

// Stuff From .h File
float Program::getFloat( int offset )
{
	if ( !CheckProgramRegOffset( "getFloat", offset ) )
	{
		return 0.0f;
	}
	return pr_globals[ offset ];
}

int Program::getInteger( int offset )
{
	if ( !CheckProgramRegOffset( "getInteger", offset ) )
	{
		return 0;
	}
	return std::bit_cast<int>( pr_globals[ offset ] );
}

float *Program::getVector( int offset )
{
	if ( !CheckProgramRegOffset( "getVector", offset, 3 ) )
	{
		return pr_globals;
	}
	return &pr_globals[ offset ];
}

const char *Program::getString( int offset )
{
	if ( !CheckProgramRegOffset( "getString", offset ) )
	{
		return "";
	}
	const int strIdx = std::bit_cast<int>( pr_globals[ offset ] );
	if ( strIdx < 0 || static_cast<size_t>( strIdx ) >= strings.size() )
	{
		gi.Error( ERR_DROP, "Program::getString: string index %d out of range [0, %zu)", strIdx, strings.size() );
		return "";
	}
	return strings[ strIdx ].s.c_str();
}

func_t Program::getFunction( int offset )
{
	if ( !CheckProgramRegOffset( "getFunction", offset ) )
	{
		return 0;
	}
	return std::bit_cast<func_t>( pr_globals[ offset ] );
}

Entity *Program::getEntity( int offset )
{
	const int entnum = getInteger( offset );
	if ( entnum > 0 )
	{
		return G_GetEntity( entnum - 1 );
	}
	return NULL;
}

TargetList *Program::getTargetList( int offset )
{
	const int entnum = getInteger( offset );
	if ( entnum < 0 )
	{
		return world->GetTargetList( -entnum );
	}
	return NULL;
}

gentity_t *Program::getEdict( int offset )
{
	const int entnum = getInteger( offset );
	if ( entnum > 0 )
	{
		Entity *ent = G_GetEntity( entnum - 1 );
		if ( ent )
		{
			return ent->edict;
		}
	}
	return NULL;
}

void Program::setFunction( int offset, func_t func )
{
	if ( !CheckProgramRegOffset( "setFunction", offset ) )
	{
		return;
	}
	pr_globals[ offset ] = std::bit_cast<float>( func );
}

void Program::setEntity( int offset, const Entity *ent )
{
	setInteger( offset, ent ? ( ent->entnum + 1 ) : 0 );
}

void Program::setTargetList( int offset, const TargetList *list )
{
	setInteger( offset, list ? -list->index : 0 );
}

void Program::setString( int offset, const char *text )
{
	if ( !CheckProgramRegOffset( "setString", offset ) )
	{
		return;
	}
	if ( static_cast<size_t>( offset ) >= strings.size() )
	{
		gi.Error( ERR_DROP, "Program::setString: string offset %d out of range [0, %zu)", offset, strings.size() );
		return;
	}
	strings[ offset ].s = text ? text : "";
	pr_globals[ offset ] = std::bit_cast<float>( offset );
}

void Program::setFloat( int offset, float value )
{
	if ( !CheckProgramRegOffset( "setFloat", offset ) )
	{
		return;
	}
	pr_globals[ offset ] = value;
}

void Program::setInteger( int offset, int value )
{
	if ( !CheckProgramRegOffset( "setInteger", offset ) )
	{
		return;
	}
	pr_globals[ offset ] = std::bit_cast<float>( value );
}

void Program::setVector( int offset, const Vector &vec )
{
	if ( !CheckProgramRegOffset( "setVector", offset, 3 ) )
	{
		return;
	}
	pr_globals[ offset + 0 ] = vec.x;
	pr_globals[ offset + 1 ] = vec.y;
	pr_globals[ offset + 2 ] = vec.z;
}

const char *Program::GetFilename( int num )
{
	if ( num < 1 || num > filenames.NumObjects() )
	{
		return "";
	}
	return filenames.ObjectAt( num );
}
