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

// Sequencer Header File

#ifndef __SEQUENCER__
#define __SEQUENCER__

#include "icarus/blockstream.h"
#include "interface.h"
#include "taskmanager.h"
#include "icarus/sequence.h"

#include <list>
#include <vector>
#include <map>
#include <algorithm>

//Defines

// The sequence flags moved into CSequence itself - see sequence.h.
// BF_ELSE and the two return codes moved into CSequencer, below.
// S_FAILED moved with them, to the top of Sequencer.cpp.

//const int MAX_ERROR_LENGTH	= 256;

//Typedefs

typedef struct bstream_s
{
	CBlockStream *stream;
	bstream_s	 *last;
} bstream_t;

// Sequencer

class CIcarus;

/*
==================================================================================================

  CSequencer

==================================================================================================
*/

class CSequencer
{
	typedef	std::map < int, CSequence * >			sequenceID_m;
	typedef std::list < CSequence * >				sequence_l;
	typedef std::map < CTaskGroup *, CSequence * >	taskSequence_m;

public:

	// ALLOCATED IN THE ZONE, NOT ON THE HEAP, and this is a unification rather
	// than a fix.
	//
	// Academy overloads these on every one of its interpreter classes and
	// Outcast overloaded them on none. ARC-25 needs one text, so one of the two
	// has to move, and the direction is the one that adds accounting rather than
	// removes it: Outcast gains what Academy has had for twenty years.
	//
	// It also settles a mismatch ARC-24 opened. A block member's data already
	// goes through the game's allocator in both games; leaving the object that
	// owns it on the global heap is the two-allocators arrangement the note in
	// blockstream.h warns about, one level up.
	//
	// WHAT IT IS NOT: it does not make the interpreter's memory visible to
	// anything that was blind to it. I claimed that from "zone in the map, jo:
	// ... ICARUS 0" without asking what the zero was measured on, and the answer
	// is on the bench's own line: df3_room is "a map with no script on it"
	// (smoke_headless.sh:4354). No sequences exist there, so no tag line is
	// printed, so the lane's ${ZONE_ICARUS:-0} prints a zero that means "absent".
	// Academy would print the same zero. See REF-31, corrected.
	inline void *operator new( size_t size )
	{	// Allocate the memory.
		return IGameInterface::GetGame()->Malloc( size );
	}

	// Overloaded delete operator.
	inline void operator delete( void *pRawData )
	{	// Free the Memory.
		IGameInterface::GetGame()->Free( pRawData );
	}

	enum
	{
		BF_ELSE			= 0x00000001,	//Block has an else id	//FIXME: This was a sloppy fix for a problem that arose from conditionals
	};

	enum
	{
		SEQ_OK,				//Command was successfully added
		SEQ_FAILED,			//An error occured while trying to insert the command
	};

	CSequencer();
	~CSequencer();

	int Init( int ownerID, CTaskManager *taskManager, CIcarus *iCARUS );
	static CSequencer *Create ( void );
	int Free( void );

	int Run( char *buffer, long size );
	int Callback( CTaskManager *taskManager, CBlock *block, int returnCode );

	CIcarus	*GetOwner( void )	{	return m_owner;	}

	// The ICARUS ID of this sequencer, and the reason it exists is worth a
	// line: the game is about to stop holding a pointer to the interpreter
	// and hold this number instead. Academy's sequencer has carried one for
	// twenty years; Outcast's never has, which is why the entity there still
	// keeps two raw pointers. See claude/DF3-Icarus-Merge-Measured.md, 12a.
	int GetID( void ) const { return m_id; }

	void SetOwnerID( int owner )	{	m_ownerID = owner;}

	int	GetOwnerID( void )						const	{	return m_ownerID;	}
	// GetInterface stood here; see the note in IcarusImplementation.h.
	CTaskManager *GetTaskManager( void )		const	{	return m_taskManager;	}

	void SetTaskManager( CTaskManager *tm)	{	if ( tm )	m_taskManager = tm;	}

	int Save( void );
	int Load( void );

// moved to public on 2/12/2 to allow calling during shutdown
	int Recall( void );
protected:

	int EvaluateConditional( CBlock *block );

	int Route( CSequence *sequence, bstream_t *bstream );
	int Flush( CSequence *owner );
	void Interrupt( void );

	bstream_t *AddStream( void );
	void DeleteStream( bstream_t *bstream );

	int AddAffect( bstream_t *bstream, int retain, int *id );

	CSequence *AddSequence( void );
	CSequence *AddSequence( CSequence *parent, CSequence *returnSeq, int flags );

	CSequence *GetSequence( int id );

	//NOTENOTE: This only removes references to the sequence, IT DOES NOT FREE THE ALLOCATED MEMORY!
	int RemoveSequence( CSequence *sequence);
	int DestroySequence( CSequence *sequence);

	int PushCommand( CBlock *command, int flag );
	CBlock *PopCommand( int flag );

	inline CSequence *ReturnSequence( CSequence *sequence );

	void CheckRun( CBlock ** );
	void CheckLoop( CBlock ** );
	void CheckAffect( CBlock ** );
	void CheckIf( CBlock ** );
	void CheckDo( CBlock ** );
	void CheckFlush( CBlock ** );

	void Prep( CBlock ** );

	int Prime( CTaskManager *taskManager, CBlock *command );

	int ParseRun( CBlock *block );
	int ParseLoop( CBlock *block, bstream_t *bstream );
	int ParseAffect( CBlock *block, bstream_t *bstream );
	int ParseIf( CBlock *block, bstream_t *bstream );
	int ParseElse( CBlock *block, bstream_t *bstream );
	int ParseTask( CBlock *block, bstream_t *bstream );

	int Affect( int id, int type );

	void AddTaskSequence( CSequence *sequence, CTaskGroup *group );
	CSequence *GetTaskSequence( CTaskGroup *group );

	//Member variables

	CIcarus		*m_owner;
	int					m_ownerID;
	int					m_id;				//Handed out by the instance, unique for the life of the process

	CTaskManager		*m_taskManager;
											//operate under different interfaces (for client side scripting)

	int					m_numCommands;		//Total number of commands for the sequencer (including all child sequences)

	sequenceID_m		m_sequenceMap;
	sequence_l			m_sequences;
	taskSequence_m		m_taskSequences;

	CSequence			*m_curSequence;
	CTaskGroup			*m_curGroup;

	bstream_t			*m_curStream;

	int					m_elseValid;
	CBlock				*m_elseOwner;
	std::vector<bstream_t*>  m_streamsCreated;
};

#endif	//__SEQUENCER__
