//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/archive.cpp                               $
// $Revision:: 12                                                             $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:35p                                                  $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Class for archiving objects
//
#include <cstdint>
#include <string>
#include "_pch_cpp.h"
#include "archive.h"

static_assert( sizeof( int ) == 4 );
static_assert( sizeof( unsigned ) == 4 );
static_assert( sizeof( short ) == 2 );
static_assert( sizeof( unsigned short ) == 2 );

static constexpr uint64_t kMaxArchiveStringLen = 16u * 1024u * 1024u;
static constexpr int kMaxArchiveClassCount = 1000000;

enum
{
	ARC_NULL, ARC_Vector, ARC_Vec3, ARC_Vec4, ARC_Integer, ARC_Unsigned, ARC_Byte, ARC_Char, ARC_Short, ARC_UnsignedShort,
	ARC_Float, ARC_Double, ARC_Boolean, ARC_String, ARC_Raw, ARC_Object, ARC_ObjectPointer,
	ARC_SafePointer, ARC_Event, ARC_EventPointer, ARC_Quat, ARC_Entity, ARC_Bool,
	ARC_NUMTYPES
};

static const char *typenames[] =
{
	"NULL", "vector", "vec3", "vec4", "int", "unsigned", "byte", "char", "short", "unsigned short",
	"float", "double", "qboolean", "string", "raw data", "object", "objectpointer",
	"safepointer", "event", "eventpointer", "quaternion", "entity", "bool"
};

static constexpr uint32_t kArchiveHeader =
	static_cast<uint32_t>( 'E' ) |
	( static_cast<uint32_t>( 'F' ) << 8 ) |
	( static_cast<uint32_t>( '2' ) << 16 );
#define ArchiveVersion	3                       // This must be changed any time the format changes!
#define ArchiveInfo     "EF2 Archive Version 3" // This must be changed any time the format changes!

CLASS_DECLARATION( Class, FileRead, NULL )
{
	{ NULL, NULL }
};

FileRead::FileRead()
{
	length = 0;
	buffer = NULL;
	pos = 0;
}

FileRead::~FileRead()
{
	Close();
}

void FileRead::Close( void )
{
	if ( buffer )
	{
		gi.Free( ( void * )buffer );
		buffer = NULL;
	}
	
	filename = "";
	length = 0;
	pos = 0;
}

const char *FileRead::Filename( void )
{
	return filename.c_str();
}

size_t FileRead::Length( void )
{
	return length;
}

size_t FileRead::Pos( void )
{
	return pos - buffer;
}

qboolean FileRead::Seek( size_t newpos )
{
	if ( !buffer )
	{
		return false;
	}
	
	if ( newpos > length )
	{
		return false;
	}
	
	pos = buffer + newpos;
	
	return true;
}

qboolean FileRead::Open( const char *name )
{
	byte *tempbuf;
	int fileLen;
	assert( name );
	
	assert( !buffer );
	Close();
	
	if ( !name )
	{
		return false;
	}
	
	fileLen = gi.FS_ReadFile( name, ( void ** )&tempbuf, true );
	if ( fileLen < 0 )
	{
		return false;
	}
	length = static_cast<size_t>( fileLen );
	// create our own space
	buffer = ( byte * )gi.Malloc( length > 0 ? static_cast<int>( length ) : 1 );
	// copy the file over to our space
	if ( length > 0 )
	{
		memcpy( buffer, tempbuf, length );
	}
	// free the file
	gi.FS_FreeFile( tempbuf );
	
	filename = name;
	pos = buffer;
	
	return true;
}

qboolean FileRead::Read( void *dest, size_t size )
{
	assert( dest );
	assert( buffer );
	assert( pos );
	
	if ( !dest || !buffer || !pos )
	{
		return false;
	}
	
	if ( size == 0 )
	{
		return false;
	}
	
	const size_t currentPos = static_cast<size_t>( pos - buffer );
	if ( currentPos > length || size > ( length - currentPos ) )
	{
		return false;
	}
	
	memcpy( dest, pos, size );
	pos += size;
	
	return true;
}

CLASS_DECLARATION( Class, Archiver, NULL )
{
	{ NULL, NULL }
};

Archiver::Archiver()
{
	file = 0;
	fileerror = false;
	harderror = true;
	archivemode = ARCHIVE_READ;
	numclassespos = 0;
	assert( ( sizeof( typenames ) / sizeof( typenames[ 0 ] ) ) == ARC_NUMTYPES );
}

Archiver::~Archiver()
{
	if ( file )
	{
		Close();
	}
	
	readfile.Close();
}

void Archiver::FileError( const char *fmt, ... )
{
	va_list	argptr;
	char		text[ 1024 ];
	
	va_start( argptr, fmt );
	vsnprintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	
	fileerror = true;
	Close();
	if ( archivemode == ARCHIVE_READ )
	{
		if ( harderror )
		{
			gi.Error( ERR_DROP, "Error while loading %s : %s\n", filename.c_str(), text );
		}
		else
		{
			gi.WPrintf( "Error while loading %s : %s\n", filename.c_str(), text );
		}
	}
	else
	{
		if ( harderror )
		{
			gi.Error( ERR_DROP, "Error while writing to %s : %s\n", filename.c_str(), text );
		}
		else
		{
			gi.WPrintf( "Error while writing to %s : %s\n", filename.c_str(), text );
		}
	}
}

int Archiver::RegisterClassPointer( Class *obj )
{
	auto [it, inserted] = classpointerMap.emplace( obj, classpointerList.NumObjects() + 1 );
	if ( inserted )
	{
		classpointerList.AddObject( obj );
	}
	return it->second;
}

void Archiver::Close( void )
{
	if ( file )
	{
		if ( archivemode == ARCHIVE_WRITE )
		{
			int numobjects;
			
			// write out the number of classpointers
			gi.FS_FSeek( file, static_cast<long>( numclassespos ), FS_SEEK_SET );
			numclassespos = gi.FS_FTell( file );
			numobjects = classpointerList.NumObjects();
			ArchiveInteger( &numobjects );
		}
		
		gi.FS_FCloseFile( file );
		file = 0;
		classpointerMap.clear();
		classpointerList.FreeObjectList();
	}
	
	readfile.Close();
	
	if ( archivemode == ARCHIVE_READ )
	{
		int i, num;
		Class * classptr;
		pointer_fixup_t *fixup;
		bool badFixup = false;
		int badIndex = 0;
		
		num = fixupList.NumObjects();
		for( i = 1; i <= num; i++ )
		{
			fixup = fixupList.ObjectAt( i );
			if ( !fixup )
			{
				continue;
			}
			if ( !fileerror && !badFixup )
			{
				if ( fixup->index <= 0 || fixup->index > classpointerList.NumObjects() )
				{
					badFixup = true;
					badIndex = fixup->index;
				}
				else
				{
					classptr = classpointerList.ObjectAt( fixup->index );
					if ( classptr == NULL )
					{
						badFixup = true;
						badIndex = fixup->index;
					}
					else if ( fixup->type == pointer_fixup_normal )
					{
						Class ** fixupptr = ( Class ** )fixup->ptr;
						*fixupptr = classptr;
					}
					else if ( fixup->type == pointer_fixup_safe )
					{
						SafePtrBase * fixupptr = ( SafePtrBase * )fixup->ptr;
						fixupptr->InitSafePtr( classptr );
					}
				}
			}
			delete fixup;
		}
		fixupList.FreeObjectList();
		classpointerList.FreeObjectList();
		classpointerMap.clear();
		if ( badFixup && !fileerror )
		{
			FileError( "Invalid pointer fixup index %d.", badIndex );
		}
	}
}

/****************************************************************************************

  File Read/Write functions

*****************************************************************************************/

qboolean Archiver::Read( const char *name, qboolean file_harderror )
{
	unsigned header = 0;
	unsigned version = 0;
	str		info;
	int      num = 0;
	int      i;
	Class    *null;
	
	harderror = file_harderror;
	
	assert( name );
	if ( !name )
	{
		FileError( "NULL pointer for filename in Archiver::Read.\n" );
		return false;
	}
	
	fileerror = false;
	
	archivemode = ARCHIVE_READ;
	
	filename = name;
	classpointerMap.clear();
	classpointerList.FreeObjectList();
	
	if ( !readfile.Open( filename.c_str() ) )
	{
		if ( file_harderror )
		{
			FileError( "Couldn't open file." );
		}
		return false;
	}
	
	ArchiveUnsigned( &header );
	if ( fileerror || header != kArchiveHeader )
	{
		readfile.Close();
		if ( !fileerror )
		{
			FileError( "Not a valid archive." );
		}
		return false;
	}
	
	ArchiveUnsigned( &version );
	if ( fileerror )
	{
		readfile.Close();
		return false;
	}
	if ( version > static_cast<unsigned int>( ArchiveVersion ) )
	{
		readfile.Close();
		FileError( "Archive is from version %u.", version );
		return false;
	}
	
	if ( version < static_cast<unsigned int>( ArchiveVersion ) )
	{
		readfile.Close();
		FileError( "Archive is out of date." );
		return false;
	}
	
	ArchiveString( &info );
	if ( fileerror )
	{
		readfile.Close();
		return false;
	}
	gi.DPrintf( "%s\n", info.c_str() );
	
	// setup out class pointers
	ArchiveInteger( &num );
	if ( fileerror || num < 0 || num > kMaxArchiveClassCount || static_cast<uint64_t>( num ) > readfile.Length() )
	{
		readfile.Close();
		if ( !fileerror )
		{
			FileError( "Invalid class pointer count %d.", num );
		}
		return false;
	}
	classpointerList.Resize( num );
	null = NULL;
	for( i = 1; i <= num; i++ )
	{
		classpointerList.AddObject( null );
	}
	
	return true;
}

qboolean Archiver::Create( const char *name, qboolean file_harderror )
{
	unsigned header;
	unsigned version;
	str      info;
	int      numZero = 0;
	
	harderror = file_harderror;
	
	assert( name );
	if ( !name )
	{
		FileError( "NULL pointer for filename in Archiver::Create.\n" );
		return false;
	}
	
	fileerror = false;
	
	archivemode = ARCHIVE_WRITE;
	
	filename = name;
	classpointerMap.clear();
	classpointerList.FreeObjectList();
	
	file = gi.FS_FOpenFileWrite( filename.c_str() );
	if ( !file )
	{
		FileError( "Couldn't open file." );
		return false;
	}
	
	header = kArchiveHeader;
	ArchiveUnsigned( &header );
	version = ArchiveVersion;
	ArchiveUnsigned( &version );
	info = ArchiveInfo;
	ArchiveString( &info );
	
	numclassespos = gi.FS_FTell( file );
	ArchiveInteger( &numZero );
	
	return true;
}

void Archiver::CheckRead( void )
{
	assert( archivemode == ARCHIVE_READ );
	if ( !fileerror && ( archivemode != ARCHIVE_READ ) )
	{
		FileError( "File read during a write operation." );
	}
}

void Archiver::CheckWrite( void )
{
	assert( archivemode == ARCHIVE_WRITE );
	if ( !fileerror && ( archivemode != ARCHIVE_WRITE ) )
	{
		FileError( "File write during a read operation." );
	}
}

uint64_t Archiver::ReadSize( void )
{
	uint64_t s = 0;
	
	if ( !fileerror )
	{
		if ( !readfile.Read( &s, sizeof( s ) ) )
		{
			FileError( "Unexpected end of archive reading size." );
			return 0;
		}
	}
	
	return s;
}

void Archiver::CheckSize( int type, uint64_t size )
{
	uint64_t s;
	
	if ( !fileerror )
	{
		s = ReadSize();
		
		if ( !fileerror && size != s )
		{
			FileError( "Invalid data size of %llu on %s.", static_cast<unsigned long long>( s ), typenames[ type ] );
		}
	}
}

void Archiver::WriteSize( uint64_t size )
{
	gi.FS_Write( &size, sizeof( size ), file );
}

int Archiver::ReadType( void )
{
	int32_t t = ARC_NULL;
	
	if ( !fileerror )
	{
		if ( !readfile.Read( &t, sizeof( t ) ) )
		{
			FileError( "Unexpected end of archive reading type." );
			return ARC_NULL;
		}
		
		return t;
	}
	
	return ARC_NULL;
}

void Archiver::WriteType( int type )
{
	const int32_t t = static_cast<int32_t>( type );
	gi.FS_Write( &t, sizeof( t ), file );
}

void Archiver::CheckType( int type )
{
	int t;
	
	assert( ( type >= 0 ) && ( type < ARC_NUMTYPES ) );
	
	if ( !fileerror )
	{
		t = ReadType();
		if ( !fileerror && t != type )
		{
			FileError( "Expecting %s", typenames[ type ] );
		}
	}
}

/****************************************************************************************

  File Archive functions

*****************************************************************************************/

#define ARCHIVE_USE_TYPES 1

void Archiver::ArchiveData( int type, void *data, size_t size )
{
	if ( archivemode == ARCHIVE_READ )
	{
#ifndef NDEBUG
		CheckRead();
#endif
#ifdef ARCHIVE_USE_TYPES
		CheckType( type );
#endif
		
		if ( !fileerror && size )
		{
			if ( !readfile.Read( data, size ) )
			{
				FileError( "Unexpected end of archive reading %s.", typenames[ type ] );
			}
		}
	}
	else
	{
#ifndef NDEBUG
		CheckWrite();
#endif
#ifdef ARCHIVE_USE_TYPES
		WriteType( type );
#endif
		
		if ( !fileerror && size )
		{
			gi.FS_Write( data, static_cast<int>( size ), file );
		}
	}
}


#define ARCHIVE( func, type )								\
void Archiver::Archive##func								\
	(																\
	type * v														\
	)																\
																	\
	{																\
	ArchiveData( ARC_##func, v, sizeof( type ) );	\
	}

	ARCHIVE( Vector, Vector );
	ARCHIVE( Integer, int );
	ARCHIVE( Unsigned, unsigned );
	ARCHIVE( Byte, byte );
	ARCHIVE( Char, char );
	ARCHIVE( Short, short );
	ARCHIVE( UnsignedShort, unsigned short );
	ARCHIVE( Float, float );
	ARCHIVE( Double, double );
	ARCHIVE( Boolean, qboolean );
	ARCHIVE( Quat, Quat );
	ARCHIVE( Bool, bool );

void Archiver::ArchiveVec3( vec3_t vec )
{
	ArchiveData( ARC_Vec3, vec, sizeof( vec3_t ) );
}

void Archiver::ArchiveVec4( vec4_t vec )
{
	ArchiveData( ARC_Vec4, vec, sizeof( vec4_t ) );
}

void Archiver::ArchiveObjectPointer( Class ** ptr )
{
	int index = 0;
	
	if ( archivemode == ARCHIVE_READ )
	{
		pointer_fixup_t *fixup;
		ArchiveData( ARC_ObjectPointer, &index, sizeof( index ) );
		
		// Check for a NULL pointer
		assert( ptr );
		if ( !ptr )
		{
			FileError( "NULL pointer in ArchiveObjectPointer." );
			return;
		}
		if ( fileerror )
		{
			*ptr = NULL;
			return;
		}
		
		//
		// see if the variable was NULL
		//
		if ( index == ARCHIVE_NULL_POINTER )
		{
			*ptr = NULL;
		}
		else
		{
			// init the pointer with NULL until we can fix it
			*ptr = NULL;
			
			fixup = new pointer_fixup_t;
			fixup->ptr = ( void ** )ptr;
			fixup->index = index;
			fixup->type = pointer_fixup_normal;
			fixupList.AddObject( fixup );
		}
	}
	else
	{
		if ( *ptr )
		{
			index = RegisterClassPointer( *ptr );
		}
		else
		{
			index = ARCHIVE_NULL_POINTER;
		}
		ArchiveData( ARC_ObjectPointer, &index, sizeof( index ) );
	}
}

void Archiver::ArchiveSafePointer( SafePtrBase * ptr )
{
	int index = 0;
	
	if ( archivemode == ARCHIVE_READ )
	{
		pointer_fixup_t *fixup;
		
		// x64 fix: archive int index (4 bytes), not pointer size sizeof(&index).
		ArchiveData( ARC_SafePointer, &index, sizeof( index ) );
		
		// Check for a NULL pointer
		assert( ptr );
		if ( !ptr )
		{
			FileError( "NULL pointer in ReadSafePointer." );
			return;
		}
		if ( fileerror )
		{
			ptr->InitSafePtr( NULL );
			return;
		}
		
		//
		// see if the variable was NULL
		//
		if ( index == ARCHIVE_NULL_POINTER )
		{
			ptr->InitSafePtr( NULL );
		}
		else
		{
			// init the pointer with NULL until we can fix it
			ptr->InitSafePtr( NULL );
			
			// Add new fixup
			fixup = new pointer_fixup_t;
			fixup->ptr = ( void ** )ptr;
			fixup->index = index;
			fixup->type = pointer_fixup_safe;
			fixupList.AddObject( fixup );
		}
	}
	else
	{
		if ( ptr->Pointer() )
		{
			Class * obj;
			
			obj = ptr->Pointer();
			index = RegisterClassPointer( obj );
		}
		else
		{
			index = ARCHIVE_NULL_POINTER;
		}
		ArchiveData( ARC_SafePointer, &index, sizeof( index ) );
	}
}

void Archiver::ArchiveEvent( Event * ev )
{
	if ( archivemode == ARCHIVE_READ )
	{
#ifndef NDEBUG
		CheckRead();
#endif
#ifdef ARCHIVE_USE_TYPES
		CheckType( ARC_Event );
#endif
		
		if ( !fileerror )
		{
			ev->Archive( *this );
		}
	}
	else
	{
#ifndef NDEBUG
		CheckWrite();
#endif
#ifdef ARCHIVE_USE_TYPES
		WriteType( ARC_Event );
#endif
		
		//FIXME!!!! Make this handle null events
		if ( ev == NULL )
		{
			NullEvent.Archive( *this );
		}
		else
		{
			ev->Archive( *this );
		}
	}
}

void Archiver::ArchiveEventPointer( Event ** ev )
{
	int index = ARCHIVE_NULL_POINTER;
	
	if ( archivemode == ARCHIVE_READ )
	{
#ifndef NDEBUG
		CheckRead();
#endif
#ifdef ARCHIVE_USE_TYPES
		CheckType( ARC_EventPointer );
#endif
		ArchiveInteger( &index );
		
		if ( !fileerror )
		{
			if ( *ev )
			{
				delete *ev;
				*ev = NULL;
			}
			if ( index == ARCHIVE_POINTER_VALID )
			{
				*ev = new Event;
				(*ev)->Archive( *this );
			}
			else if ( index != ARCHIVE_NULL_POINTER )
			{
				FileError( "Invalid EventPointer index %d.", index );
			}
		}
	}
	else
	{
#ifndef NDEBUG
		CheckWrite();
#endif
		if ( *ev )
		{
			index = ARCHIVE_POINTER_VALID;
		}
		else
		{
			index = ARCHIVE_NULL_POINTER;
		}
		
#ifdef ARCHIVE_USE_TYPES
		WriteType( ARC_EventPointer );
#endif
		
		ArchiveInteger( &index );
		if ( *ev )
		{
			(*ev)->Archive( *this );
		}
	}
}

void Archiver::ArchiveString( str * string )
{
	if ( archivemode == ARCHIVE_READ )
	{
#ifndef NDEBUG
		CheckRead();
#endif
#ifdef ARCHIVE_USE_TYPES
		CheckType( ARC_String );
#endif
		
		if ( !fileerror )
		{
			const uint64_t s = ReadSize();
			if ( !fileerror )
			{
				const size_t remaining = readfile.Length() - readfile.Pos();
				if ( s > kMaxArchiveStringLen || s > static_cast<uint64_t>( remaining ) )
				{
					FileError( "Invalid string length %llu.", static_cast<unsigned long long>( s ) );
					return;
				}
				if ( s > 0 )
				{
					std::string data( static_cast<size_t>( s ), '\0' );
					if ( !readfile.Read( data.data(), static_cast<size_t>( s ) ) )
					{
						FileError( "Unexpected end of archive reading string." );
						return;
					}
					*string = data.c_str();
				}
				else
				{
					*string = "";
				}
			}
		}
	}
	else
	{
#ifndef NDEBUG
		CheckWrite();
#endif
#ifdef ARCHIVE_USE_TYPES
		WriteType( ARC_String );
#endif
		const uint64_t len = static_cast<uint64_t>( string->length() );
		WriteSize( len );
		if ( len > 0 )
		{
			gi.FS_Write( string->c_str(), static_cast<int>( len ), file );
		}
	}
}

Class * Archiver::ReadObject( void )
{
	ClassDef	*cls;
	Class		*obj;
	str		classname;
	size_t	objstart;
	size_t	endpos;
	int      index = 0;
	uint64_t	size = 0;
	qboolean isent;
	int      type;
	
	CheckRead();
	
	type = ReadType();
	if ( fileerror )
	{
		return NULL;
	}
	if ( ( type != ARC_Object ) && ( type != ARC_Entity ) )
	{
		FileError( "Expecting %s or %s", typenames[ ARC_Object ], typenames[ ARC_Entity ] );
		return NULL;
	}
	
	size = ReadSize();
	if ( fileerror )
	{
		return NULL;
	}
	ArchiveString( &classname );
	if ( fileerror )
	{
		return NULL;
	}
	
	cls = getClass( classname.c_str() );
	if ( !cls )
	{
		FileError( "Invalid class %s.", classname.c_str() );
		return NULL;
	}
	
	isent = checkInheritance( &Entity::ClassInfo, cls );
	if ( type == ARC_Entity )
	{
		if ( !isent )
		{
			FileError( "Non-Entity class object '%s' saved as an Entity based object.", classname.c_str() );
			return NULL;
		}
		
		ArchiveInteger( &level.spawn_entnum );
		//
		// make sure to setup spawnflags properly
		//
		ArchiveInteger( &level.spawnflags );
	}
	else if ( isent )
	{
		FileError( "Entity class object '%s' saved as non-Entity based object.", classname.c_str() );
		return NULL;
	}
	
	ArchiveInteger( &index );
	if ( fileerror )
	{
		return NULL;
	}
	if ( index <= 0 || index > classpointerList.NumObjects() )
	{
		FileError( "Invalid class pointer index %d.", index );
		return NULL;
	}
	objstart = readfile.Pos();
	if ( size > static_cast<uint64_t>( readfile.Length() - objstart ) )
	{
		FileError( "Object size %llu exceeds remaining archive data.", static_cast<unsigned long long>( size ) );
		return NULL;
	}
	
	obj = ( Class * )cls->newInstance();
	if ( !obj )
	{
		FileError( "Failed to on new instance of class %s.", classname.c_str() );
		return NULL;
	}
	else
	{
		obj->Archive( *this );
	}
	
	if ( !fileerror )
	{
		endpos = readfile.Pos();
		if ( endpos < objstart || static_cast<uint64_t>( endpos - objstart ) > size )
		{
			FileError( "Object read past end of object's data" );
		}
		else if ( static_cast<uint64_t>( endpos - objstart ) < size )
		{
			FileError( "Object didn't read entire data from file" );
		}
	}
	
	//
	// register this pointer with our list
	//
	classpointerList.AddObjectAt( index, obj );
	
	return obj;
}

void Archiver::ArchiveObject( Class *obj )
{
	str		classname;
	int      index = 0;
	uint64_t	size = 0;
	qboolean isent;
	
	if ( archivemode == ARCHIVE_READ )
	{
		ClassDef	*cls;
		size_t	objstart;
		size_t	endpos;
		int      type;
		
		CheckRead();
		type = ReadType();
		if ( fileerror )
		{
			return;
		}
		if ( ( type != ARC_Object ) && ( type != ARC_Entity ) )
		{
			FileError( "Expecting %s or %s", typenames[ ARC_Object ], typenames[ ARC_Entity ] );
			return;
		}
		
		size = ReadSize();
		if ( fileerror )
		{
			return;
		}
		ArchiveString( &classname );
		if ( fileerror )
		{
			return;
		}
		
		cls = getClass( classname.c_str() );
		if ( !cls )
		{
			FileError( "Invalid class %s.", classname.c_str() );
			return;
		}
		
		if ( obj->classinfo() != cls )
		{
			FileError( "Archive has a '%s' object, but was expecting a '%s' object.", classname.c_str(), obj->getClassname() );
			return;
		}
		
		isent = obj->isSubclassOf( Entity );
		if ( type == ARC_Entity )
		{
			int entnum;
			if ( !isent )
			{
				FileError( "Non-Entity class object '%s' saved as an Entity based object.", classname.c_str() );
				return;
			}
			
			ArchiveInteger( &entnum );
			( ( Entity * )obj )->SetEntNum( entnum );
			//
			// make sure to setup spawnflags properly
			//
			ArchiveInteger( &level.spawnflags );
		}
		else if ( isent )
		{
			FileError( "Entity class object '%s' saved as non-Entity based object.", classname.c_str() );
			return;
		}
		
		ArchiveInteger( &index );
		if ( fileerror )
		{
			return;
		}
		if ( index <= 0 || index > classpointerList.NumObjects() )
		{
			FileError( "Invalid class pointer index %d.", index );
			return;
		}
		objstart = readfile.Pos();
		if ( size > static_cast<uint64_t>( readfile.Length() - objstart ) )
		{
			FileError( "Object size %llu exceeds remaining archive data.", static_cast<unsigned long long>( size ) );
			return;
		}
		
		obj->Archive( *this );
		
		if ( !fileerror )
		{
			endpos = readfile.Pos();
			if ( endpos < objstart || static_cast<uint64_t>( endpos - objstart ) > size )
			{
				FileError( "Object read past end of object's data" );
			}
			else if ( static_cast<uint64_t>( endpos - objstart ) < size )
			{
				FileError( "Object didn't read entire data from file" );
			}
		}
		
		//
		// register this pointer with our list
		//
		classpointerList.AddObjectAt( index, obj );
	}
	else
	{
		int64_t	sizepos;
		int64_t	objstart = 0;
		int64_t	endpos;
		
		assert( obj );
		if ( !obj )
		{
			FileError( "NULL object in WriteObject" );
			return;
		}
		
		isent = obj->isSubclassOf( Entity );
		
		CheckWrite();
		if ( isent )
		{
			WriteType( ARC_Entity );
		}
		else
		{
			WriteType( ARC_Object );
		}
		
		sizepos = gi.FS_FTell( file );
		size = 0;
		WriteSize( size );
		
		classname = obj->getClassname();
		ArchiveString( &classname );
		
		if ( isent )
		{
			// Write out the entity number
			ArchiveInteger( &( ( Entity * )obj )->entnum );
			//
			// make sure to setup spawnflags properly
			//
			ArchiveInteger( &( ( Entity * )obj )->spawnflags );
		}
		
		// write out pointer index for this class pointer
		index = RegisterClassPointer( obj );
		ArchiveInteger( &index );
		
		if ( !fileerror )
		{
			objstart = gi.FS_FTell( file );
			obj->Archive( *this );
		}
		
		if ( !fileerror )
		{
			endpos = gi.FS_FTell( file );
			size = static_cast<uint64_t>( endpos - objstart );
			gi.FS_FSeek( file, static_cast<long>( sizepos ), FS_SEEK_SET );
			WriteSize( size );
			
			if ( !fileerror )
			{
				gi.FS_FSeek( file, static_cast<long>( endpos ), FS_SEEK_SET );
			}
		}
	}
}
