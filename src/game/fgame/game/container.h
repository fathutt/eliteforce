//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/container.h                                   $
// $Revision:: 12                                                             $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 8:53a                                                 $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Base class for a dynamic array.  Allows adding, removing, index of,
// and finding of entries with specified value.  NOTE: indices in container
// are 1 based, not 0.  This means that loops must check from 1 up to and including
// NumObjects()  (ei. for( i = 1; i <= list.NumObjects(); i++ ) ).
//
// FIXME: Someday make this 0 based and update all code to match.
//
// WARNING: This file is shared between game, cgame and possibly the user interface.
// It is instanced in each one of these directories because of the way that SourceSafe works.
//

#ifndef __CONTAINER_H__
#define __CONTAINER_H__

#include <qcommon/platform.h>

#include "g_local.h"
extern game_import_t gi;

#define CONTAINER_Error gi.Error
#define CONTAINER_DPrintf gi.DPrintf
#define CONTAINER_WDPrintf gi.WDPrintf

#include <stdlib.h>

class Archiver;
template< class Type >
class Container
	{
	private:
		Type	*objlist;
		int	numobjects;
		int	maxobjects;

	public:
					Container();
					Container( const Container& other );
					Container( Container&& other ) noexcept;
					~Container();

		Container&	operator=( const Container& other );
		Container&	operator=( Container&& other ) noexcept;

		void		FreeObjectList( void );
		void		ClearObjectList( void );
		int			NumObjects( void ) const;
		void		Resize( int maxelements );
		void		SetObjectAt( int index, const Type& obj );
		int			AddObject( const Type& obj );
		int			AddUniqueObject( const Type& obj );
		void  		AddObjectAt( int index, const Type& obj );
		int			IndexOfObject( const Type& obj );
		int			IndexOfObject( const Type& obj ) const;
		qboolean	ObjectInList( const Type& obj );
		Type&		ObjectAt( const int index ) const;
		Type		*AddressOfObjectAt( int index );
		void		InsertObjectAt( int index, const Type& obj );
		void		RemoveObjectAt( int index );
		void		RemoveObject( const Type& obj );
		Type&		operator[]( const int index ) const;
#if defined( GAME_DLL )
      void     Archive( Archiver &arc );
#endif
	};

template< class Type >
Container<Type>::Container()
	{
   objlist = NULL;
	FreeObjectList();
	}

template< class Type >
Container<Type>::Container( const Container& other )
	: objlist( NULL ), numobjects( 0 ), maxobjects( 0 )
	{
	if ( other.numobjects > 0 && other.objlist )
		{
		maxobjects = other.numobjects;
		objlist = new Type[ maxobjects ];
		numobjects = other.numobjects;
		for ( int i = 0; i < numobjects; i++ )
			{
			objlist[ i ] = other.objlist[ i ];
			}
		}
	}

template< class Type >
Container<Type>::Container( Container&& other ) noexcept
	: objlist( other.objlist ), numobjects( other.numobjects ), maxobjects( other.maxobjects )
	{
	other.objlist = NULL;
	other.numobjects = 0;
	other.maxobjects = 0;
	}

template< class Type >
Container<Type>::~Container()
	{
	FreeObjectList();
	}

template< class Type >
Container<Type>& Container<Type>::operator=( const Container& other )
	{
	if ( this == &other )
		{
		return *this;
		}
	FreeObjectList();
	if ( other.numobjects > 0 && other.objlist )
		{
		maxobjects = other.numobjects;
		objlist = new Type[ maxobjects ];
		numobjects = other.numobjects;
		for ( int i = 0; i < numobjects; i++ )
			{
			objlist[ i ] = other.objlist[ i ];
			}
		}
	return *this;
	}

template< class Type >
Container<Type>& Container<Type>::operator=( Container&& other ) noexcept
	{
	if ( this == &other )
		{
		return *this;
		}
	FreeObjectList();
	objlist = other.objlist;
	numobjects = other.numobjects;
	maxobjects = other.maxobjects;
	other.objlist = NULL;
	other.numobjects = 0;
	other.maxobjects = 0;
	return *this;
	}

template< class Type >
void Container<Type>::FreeObjectList
	(
	void
	)

	{
	if ( objlist )
		{
		delete[] objlist;
		}
	objlist = NULL;
	numobjects = 0;
	maxobjects = 0;
	}

template< class Type >
void Container<Type>::ClearObjectList
	(
	void
	)

	{
	// only delete the list if we have objects in it
	if ( objlist && numobjects )
		{
		delete[] objlist;

		if ( maxobjects == 0 )
			{
			objlist = NULL;
			return;
			}

		objlist = new Type[ maxobjects ];
		numobjects = 0;
		}
	}

template< class Type >
int Container<Type>::NumObjects
	(
	void
	) const

	{
	return numobjects;
	}

template< class Type >
void Container<Type>::Resize
	(
	int maxelements
	)

	{
	Type *temp;
	int i;

   assert( maxelements >= 0 );

   if ( maxelements <= 0 )
      {
      FreeObjectList();
      return;
      }

	if ( !objlist )
		{
		maxobjects = maxelements;
		objlist = new Type[ maxobjects ];
		}
	else
		{
		temp = objlist;
		maxobjects = maxelements;
		if ( maxobjects < numobjects )
			{
			maxobjects = numobjects;
			}

		objlist = new Type[ maxobjects ];
		for( i = 0; i < numobjects; i++ )
			{
			objlist[ i ] = temp[ i ];
			}
		delete[] temp;
		}
	}

template< class Type >
void Container<Type>::SetObjectAt
	(
	int index,
	const Type& obj
	)

	{
	if ( !objlist || ( index <= 0 ) || ( index > numobjects ) )
		{
		CONTAINER_Error( ERR_DROP, "Container::SetObjectAt : index out of range" );
		return;
		}

	objlist[ index - 1 ] = obj;
	}

template< class Type >
int Container<Type>::AddObject
	(
	const Type& obj
	)

	{
	if ( !objlist )
		{
		Resize( 10 );
		}

	if ( numobjects == maxobjects )
		{
		Resize( maxobjects * 2 );
		}

	objlist[ numobjects ] = obj;
	numobjects++;

	return numobjects;
	}

template< class Type >
int Container<Type>::AddUniqueObject
	(
	const Type& obj
	)

	{
   int index;

   index = IndexOfObject( obj );
   if ( !index )
      index = AddObject( obj );
   return index;
	}

template< class Type >
void Container<Type>::AddObjectAt
	(
	int index,
	const Type& obj
	)

	{
	if ( index <= 0 )
		{
		CONTAINER_Error( ERR_DROP, "Container::AddObjectAt : index out of range" );
		return;
		}
   if ( index > maxobjects )
      {
      Resize( index );
      }
   if ( index > numobjects )
      {
      numobjects = index;
      }
   SetObjectAt( index, obj );
	}

template< class Type >
int Container<Type>::IndexOfObject
	(
	const Type& obj
	)

	{
	int i;

	if ( !objlist )
		return 0;

	for( i = 0; i < numobjects; i++ )
		{
		if ( objlist[ i ] == obj )
			{
			return i + 1;
			}
		}

	return 0;
	}

template< class Type >
int Container<Type>::IndexOfObject
	(
	const Type& obj
	) const

	{
	int i;

	if ( !objlist )
		return 0;

	for( i = 0; i < numobjects; i++ )
		{
		if ( objlist[ i ] == obj )
			{
			return i + 1;
			}
		}

	return 0;
	}

template< class Type >
qboolean Container<Type>::ObjectInList
	(
	const Type& obj
	)

	{
	if ( !IndexOfObject( obj ) )
		{
		return false;
		}

	return true;
	}

template< class Type >
Type& Container<Type>::ObjectAt
	(
	int index
	) const

	{
	if ( !objlist || ( index <= 0 ) || ( index > numobjects ) )
		{
		CONTAINER_Error( ERR_DROP, "Container::ObjectAt : index out of range" );
		}

	return objlist[ index - 1 ];
	}

template< class Type >
Type * Container<Type>::AddressOfObjectAt
	(
	int index
	)

	{
	if ( !objlist || ( index <= 0 ) || ( index > numobjects ) )
		{
		return nullptr;
		}
	return &objlist[ index - 1 ];
	}

template< class Type >
void Container<Type>::InsertObjectAt
	(
	int index,
	const Type& obj
	)

	{
	if ( ( index <= 0 ) || ( index > numobjects + 1 ) )
		{
		CONTAINER_Error( ERR_DROP, "Container::InsertObjectAt : index out of range" );
		return;
		}

	Type copyObj( obj );
	const int newNum = numobjects + 1;
	const int arrayIndex = index - 1;

	if ( newNum > maxobjects )
		{
		int newMax = maxobjects > 0 ? maxobjects * 2 : 10;
		if ( newMax < newNum )
			{
			newMax = newNum;
			}
		Type *temp = objlist;
		objlist = new Type[ newMax ];
		maxobjects = newMax;
		if ( temp )
			{
			for ( int i = 0; i < arrayIndex; i++ )
				{
				objlist[ i ] = temp[ i ];
				}
			for ( int i = newNum - 1; i > arrayIndex; i-- )
				{
				objlist[ i ] = temp[ i - 1 ];
				}
			delete[] temp;
			}
		objlist[ arrayIndex ] = copyObj;
		}
	else
		{
		for ( int i = newNum - 1; i > arrayIndex; i-- )
			{
			objlist[ i ] = objlist[ i - 1 ];
			}
		objlist[ arrayIndex ] = copyObj;
		}
	numobjects = newNum;
	}

template< class Type >
void Container<Type>::RemoveObjectAt
	(
	int index
	)

	{
	int i;

	if ( !objlist )
		{
      CONTAINER_WDPrintf( "Container::RemoveObjectAt : Empty list\n" );
		return;
		}

	if ( ( index <= 0 ) || ( index > numobjects ) )
		{
		CONTAINER_Error( ERR_DROP, "Container::RemoveObjectAt : index out of range" );
		return;
		}

	i = index - 1;
	numobjects--;
	for( i = index - 1; i < numobjects; i++ )
		{
		objlist[ i ] = objlist[ i + 1 ];
		}
	}

template< class Type >
void Container<Type>::RemoveObject
	(
	const Type& obj
	)

	{
	int index;

	index = IndexOfObject( obj );
	if ( !index )
		{
      CONTAINER_WDPrintf( "Container::RemoveObject : Object not in list\n" );
		return;
		}

	RemoveObjectAt( index );
	}

template< class Type >
Type& Container<Type>::operator[]( const int index ) const
{
	return ObjectAt( index + 1 );
}

#endif /* container.h */
