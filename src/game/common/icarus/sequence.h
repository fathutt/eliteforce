/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// Sequence Header File

#ifndef __SEQUENCE__
#define __SEQUENCE__

#include "icarus/blockstream.h"

// NOT interface.h: it reaches g_shared.h, which is one game's own header,
// and this file is about to belong to both. What it was wanted for is two
// forward declarations and vec3_t, and blockstream.h already carries vec3_t.
class CSequencer;
class CTaskManager;

class CIcarus;

class CSequence
{

	typedef std::list < CSequence * >	sequence_l;
	typedef std::list < CBlock * >		block_l;

public:

	//Constructors / Destructors
	CSequence( void );
	~CSequence( void );

	//Creation and deletion
	static CSequence *Create( void );
	void Delete( void );

	//Organization functions
	void AddChild( CSequence * );
	void RemoveChild( CSequence * );

	void SetParent( CSequence * );
	CSequence *GetParent( void )	const	{	return m_parent;	}

	//Block manipulation
	CBlock *PopCommand( int );
	int PushCommand( CBlock *, int );

	//Flag utilties
	void SetFlag( int );
	void RemoveFlag( int, bool = false );
	int  HasFlag( int );
	int	 GetFlags( void )		const	{	return m_flags;		}
	void SetFlags( int flags )	{	m_flags = flags;	}

	//Various encapsulation utilities
	int GetIterations( void )		const	{	return m_iterations;	}
	void SetIterations( int it )	{	m_iterations = it;		}

	int GetID( void )		const	{	return m_id;			}
	void SetID( int id )	{	m_id = id;				}

	CSequence *GetReturn( void )	const	{	return m_return;		}

	void SetReturn ( CSequence *sequence );

	int GetNumCommands( void )	const	{	return m_numCommands;	}
	int GetNumChildren( void )	const	{	return (int) m_children.size();	}

	CSequence *GetChildByIndex( int iIndex );
	bool HasChild( CSequence *sequence );



	// ALLOCATED IN THE ZONE, NOT ON THE HEAP, and for Outcast that is a change.
	//
	// Academy has always overloaded these; Outcast's CSequence went through the
	// global new. One text for two games means one of them moves, and the
	// direction is the one that adds accounting rather than removes it.
	//
	// THE COMMIT THAT BROUGHT THIS FILE HERE JUSTIFIED IT WRONGLY, and the
	// correction belongs next to the code rather than only in a message nobody
	// will re-read. It said the change made Outcast's interpreter memory visible
	// where it had been invisible, citing "zone in the map, jo: ... ICARUS 0".
	// That zero is measured on df3_room, which the bench itself calls "a map
	// with no script on it" (smoke_headless.sh:4354): no sequences exist there,
	// no tag line is printed, and the lane's ${ZONE_ICARUS:-0} turned an absent
	// line into a zero. Academy printed the same zero on the same map. The
	// allocator change stands; the reason it was given does not.
	//
	// The lane no longer prints that zero: it says "ICARUS absent" and the
	// number of tag lines beside it - BEN-88. So this paragraph is history
	// rather than a warning, and the figure is readable again, on a map that
	// actually runs a script.
	inline void *operator new( size_t size )
	{	// Allocate the memory.
		return IGameInterface::GetGame()->Malloc( size );
	}

	// Overloaded delete operator.
	inline void operator delete( void *pRawData )
	{	// Free the Memory.
		IGameInterface::GetGame()->Free( pRawData );
	}

	int LoadCommand( CBlock *block );

	int Save( void );
	int Load( void );

	enum
	{
		SQ_COMMON		= 0x00000000, 	//Common one-pass sequence
		SQ_LOOP			= 0x00000001, 	//Looping sequence
		SQ_RETAIN		= 0x00000002, 	//Inside a looping sequence list, retain the information
		SQ_AFFECT		= 0x00000004, 	//Affect sequence
		SQ_RUN			= 0x00000008,	//A run block
		SQ_PENDING		= 0x00000010,	//Pending use, don't free when flushing the sequences
		SQ_CONDITIONAL	= 0x00000020,	//Conditional statement
		SQ_TASK			= 0x00000040,	//Task block
	};

	enum
	{
		POP_FRONT,
		POP_BACK,
		PUSH_FRONT,
		PUSH_BACK
	};

protected:

	int SaveCommand( CBlock *block );


	//Organization information
	sequence_l				m_children;

	CSequence				*m_parent;
	CSequence				*m_return;

	//Data information
	block_l					m_commands;
	int						m_flags;
	int						m_iterations;
	int						m_id;
	int						m_numCommands;
};

#endif	//__SEQUENCE__
