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

// A SHARED HEADER NAMES WHAT IT NEEDS, because it has no game's include order
// to lean on. Academy's copy included nothing at all and compiled only because
// every file that reached it had already included the rest; Outcast's named
// its own game's interface.h, which does not exist on the other side. Both
// answers were local, and neither survives being compiled twice.
#include "icarus/IcarusInterface.h"
#include "icarus/blockstream.h"
#include "icarus/sequence.h"

#include <list>
#include <map>
#include <vector>

class CIcarus;
class CTaskManager;
class CTaskGroup;

//Defines


//const int MAX_ERROR_LENGTH	= 256;

//Typedefs

typedef struct bstream_s
{
	CBlockStream *stream;
	bstream_s	 *last;
} bstream_t;

// Sequencer

/*
==================================================================================================

  CSequencer

==================================================================================================
*/

class CSequencer
{
	// THE MAP FROM SEQUENCE ID TO SEQUENCE IS GONE, AND THE ARGUMENT IS NOT
	// THE ONE THAT RETIRED THE CHILDREN MAP.
	//
	// c943d9a removed CSequence's m_childrenMap because it went stale: the
	// removal path never touched it. This map does not have that defect -
	// Outcast maintained it at all six places (cleared in Recall, erased in
	// Flush and DestroySequence, written by both AddSequence overloads, and
	// rebuilt in Load beside the list). It was correct.
	//
	// It goes anyway, and the evidence is one level up: CIcarus::GetSequence(
	// int ) walks a list linearly in BOTH games, and that list holds every
	// sequence in the game rather than one sequencer's handful. Keeping an
	// index over the small collection while the large one next door is a scan
	// is not a performance design; it is two representations of one truth, for
	// no gain that anybody measured. One object cannot disagree with itself.
	typedef std::list < CSequence * >				sequence_l;
	typedef std::map < CTaskGroup *, CSequence * >	taskSequence_m;

public:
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

protected:
	~CSequencer();

public:
	int GetID() { return m_id;};

	int Init( int ownerID, CTaskManager *taskManager);
	static CSequencer *Create ( void );
	void Free();

	int Run( char *buffer, long size);
	int Callback( CTaskManager *taskManager, CBlock *block, int returnCode);

	void SetOwnerID( int owner )	{	m_ownerID = owner;}

	int	GetOwnerID( void )						const	{	return m_ownerID;	}

	CTaskManager *GetTaskManager( void )		const	{	return m_taskManager;	}

	void SetTaskManager( CTaskManager *tm)	{	if ( tm )	m_taskManager = tm;	}

	int Save();
	int Load( void );

	// Overloaded new operator.
	inline void *operator new( size_t size )
	{	// Allocate the memory.
		return IGameInterface::GetGame()->Malloc( size );
	}

	// Overloaded delete operator.
	inline void operator delete( void *pRawData )
	{	// Free the Memory.
		IGameInterface::GetGame()->Free( pRawData );
	}

// moved to public on 2/12/2 to allow calling during shutdown
	int Recall();
protected:

	int EvaluateConditional( CBlock *block);

	int Route( CSequence *sequence, bstream_t *bstream );
	int Flush( CSequence *owner);
	void Interrupt( void );

	bstream_t *AddStream( void );
	void DeleteStream( bstream_t *bstream );

	int AddAffect( bstream_t *bstream, int retain, int *id);

	CSequence *AddSequence();
	CSequence *AddSequence( CSequence *parent, CSequence *returnSeq, int flags);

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

	int Prime( CTaskManager *taskManager, CBlock *command);

	int ParseRun( CBlock *block );
	int ParseLoop( CBlock *block, bstream_t *bstream );
	int ParseAffect( CBlock *block, bstream_t *bstream);
	int ParseIf( CBlock *block, bstream_t *bstream);
	int ParseElse( CBlock *block, bstream_t *bstream);
	int ParseTask( CBlock *block, bstream_t *bstream );

	int Affect( int id, int type );

	void AddTaskSequence( CSequence *sequence, CTaskGroup *group );
	CSequence *GetTaskSequence( CTaskGroup *group );

	//Member variables

	int					m_ownerID;

	CTaskManager		*m_taskManager;

	int					m_numCommands;		//Total number of commands for the sequencer (including all child sequences)

	sequence_l			m_sequences;
	taskSequence_m		m_taskSequences;

	CSequence			*m_curSequence;
	CTaskGroup			*m_curGroup;

	bstream_t			*m_curStream;

	int					m_elseValid;
	CBlock				*m_elseOwner;
	std::vector<bstream_t*>  m_streamsCreated;

	int					m_id;
};

#endif	//__SEQUENCER__
