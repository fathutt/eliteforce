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

// ICARUS Instance
//
//	-- jweier

// this include must remain at the top of every Icarus CPP file
#include "icarus.h"
#include <vector>
#include "IcarusImplementation.h"

#include <assert.h>
#include <memory>
#include "core/saved_game_helper.h"
#include "icarus/IcarusInterface.h"

// The one instance in this process. Outcast builds it through
// CIcarus::Create and hands it around as the global iICARUS in
// g_ICARUS.cpp; this pointer is that same object, remembered so that the
// interface's static getter can answer without inventing a second
// construction path. GetIcarus therefore NEVER constructs in this game - it
// answers with what Create made, or with nothing - which is enough for both
// callers: the game asks with constructIfNecessary false exactly where the
// other game does, to avoid building an interpreter just to tear one down.
static CIcarus *s_instance = NULL;

IIcarusInterface *IIcarusInterface::GetIcarus( int flavor, bool constructIfNecessary )
{
	// The flavor is ignored, for the same reason it is ignored in the game
	// interface next door: two games are two shared libraries and never share
	// a process, so one instance is all there is. See
	// claude/DF3-Icarus-Merge-Measured.md, section 6.
	return s_instance;
}

void IIcarusInterface::DestroyIcarus( void )
{
	if ( s_instance )
	{
		s_instance->Delete();
	}
}

IIcarusInterface::~IIcarusInterface()
{
}

// Instance

CIcarus::CIcarus( void )
{
	m_GUID = 0;

	m_ulBufferCurPos = 0;
	m_ulBytesRead = 0;
	m_byBuffer = NULL;

#ifdef _DEBUG

	m_DEBUG_NumSequencerAlloc		= 0;
	m_DEBUG_NumSequencerFreed		= 0;
	m_DEBUG_NumSequencerResidual	= 0;

	m_DEBUG_NumSequenceAlloc	= 0;
	m_DEBUG_NumSequenceFreed	= 0;
	m_DEBUG_NumSequenceResidual	= 0;

#endif

}

CIcarus::~CIcarus( void )
{
}

/*
-------------------------
Create
-------------------------
*/

CIcarus *CIcarus::Create( void )
{
	CIcarus *instance = new CIcarus;

	s_instance = instance;

#ifdef _DEBUG
	Com_Printf( "ICARUS Instance successfully created\n" );
#endif

	return instance;
}

/*
-------------------------
Free
-------------------------
*/

int CIcarus::Free( void )
{
	sequencer_l::iterator	sri;

	// nothing runs at a level's end, so whatever is still doomed goes now
	ReapDoomed( true );

	//Delete any residual sequencers
	STL_ITERATE( sri, m_sequencers )
	{
		// Free(), not delete. CSequencer's destructor is protected and Free()
		// ends in "delete this" - Academy's shape, and now the only shape,
		// because there is one CSequencer text for both games.
		(*sri)->Free();

#ifdef _DEBUG

		m_DEBUG_NumSequencerResidual++;

#endif

	}

	m_sequencers.clear();
	m_sequencerMap.clear();
	m_signals.clear();

	sequence_l::iterator	si;

	//Delete any residual sequences
	STL_ITERATE( si, m_sequences )
	{
		delete (*si);

#ifdef _DEBUG

		m_DEBUG_NumSequenceResidual++;

#endif

	}

	m_sequences.clear();

	return true;
}

/*
-------------------------
Delete
-------------------------
*/

int CIcarus::Delete( void )
{

	Free();

#ifdef _DEBUG
	Com_Printf( "\nICARUS Instance Debug Info:\n---------------------------\n" );
	Com_Printf( "Sequencers Allocated:\t%d\n", m_DEBUG_NumSequencerAlloc );
	Com_Printf( "Sequencers Freed:\t\t%d\n", m_DEBUG_NumSequencerFreed );
	Com_Printf( "Sequencers Residual:\t%d\n\n", m_DEBUG_NumSequencerResidual );
	Com_Printf( "Sequences Allocated:\t%d\n", m_DEBUG_NumSequenceAlloc );
	Com_Printf( "Sequences Freed:\t\t%d\n", m_DEBUG_NumSequenceFreed );
	Com_Printf( "Sequences Residual:\t\t%d\n\n", m_DEBUG_NumSequenceResidual );
	Com_Printf( "\n" );
#endif

	if ( s_instance == this )
	{
		s_instance = NULL;
	}

	delete this;

	return true;
}

/*
-------------------------
GetSequencer
-------------------------
*/

CSequencer *CIcarus::GetSequencer( int ownerID )
{
	CSequencer		*sequencer = CSequencer::Create();
	CTaskManager	*taskManager = CTaskManager::Create();

	sequencer->Init( ownerID, taskManager );

	taskManager->Init( sequencer );

	STL_INSERT( m_sequencers, sequencer );

	m_sequencerMap[ sequencer->GetID() ] = sequencer;

#ifdef _DEBUG

	m_DEBUG_NumSequencerAlloc++;

#endif

	return sequencer;
}

/*
-------------------------
DeleteSequencer
-------------------------
*/

void CIcarus::DeleteSequencer( CSequencer *sequencer )
{
	// added 2/12/2 to properly delete blocks that were passed to the task manager
	sequencer->Recall();

	CTaskManager	*taskManager = sequencer->GetTaskManager();

	if ( taskManager )
	{
		taskManager->Free();
		delete taskManager;
	}

	m_sequencers.remove( sequencer );
	m_sequencerMap.erase( sequencer->GetID() );

	// Free() DESTROYS IT. The "delete sequencer;" that stood here was a second
	// destruction of the same object, and it only ever compiled because
	// Outcast's own CSequencer had a public destructor and a Free() that did
	// not delete. Sharing the class exposed it: the merged Free() is Academy's
	// and ends in "delete this".
	sequencer->Free();

#ifdef _DEBUG

	m_DEBUG_NumSequencerFreed++;

#endif

}

/*
-------------------------
GetSequence
-------------------------
*/

CSequence *CIcarus::GetSequence( void )
{
	CSequence	*sequence = CSequence::Create();

	//Assign the GUID
	sequence->SetID( m_GUID++ );

	STL_INSERT( m_sequences, sequence );

#ifdef _DEBUG

	m_DEBUG_NumSequenceAlloc++;

#endif

	return sequence;
}

/*
-------------------------
GetSequence
-------------------------
*/

CSequence *CIcarus::GetSequence( int id )
{
	sequence_l::iterator	si;
	STL_ITERATE( si, m_sequences )
	{
		if ( (*si)->GetID() == id )
			return (*si);
	}

	return NULL;
}

/*
-------------------------
DeleteSequence
-------------------------
*/

void CIcarus::DeleteSequence( CSequence *sequence )
{
	m_sequences.remove( sequence );

	delete sequence;

#ifdef _DEBUG

	m_DEBUG_NumSequenceFreed++;

#endif
}

/*
-------------------------
AllocateSequences
-------------------------
*/

int CIcarus::AllocateSequences( int numSequences, int *idTable )
{
	CSequence	*sequence;

	for ( int i = 0; i < numSequences; i++ )
	{
		//If the GUID of this sequence is higher than the current, take this a the "current" GUID
		if ( idTable[i] > m_GUID )
			m_GUID = idTable[i];

		//Allocate the container sequence
		if ( ( sequence = GetSequence() ) == NULL )
			return false;

		//Override the given GUID with the real one
		sequence->SetID( idTable[i] );
	}

	return true;
}

/*
-------------------------
SaveSequenceIDTable
-------------------------
*/

int CIcarus::SaveSequenceIDTable( void )
{
	//Save out the number of sequences to follow
	int		numSequences = m_sequences.size();

	BufferWrite( &numSequences, sizeof( numSequences ) );

	//Sequences are saved first, by ID and information
	sequence_l::iterator	sqi;

	//First pass, save all sequences ID for reconstruction
	int	*idTable = new int[ numSequences ];
	int	itr = 0;

	if ( idTable == NULL )
		return false;

	STL_ITERATE( sqi, m_sequences )
	{
		idTable[itr++] = (*sqi)->GetID();
	}

	BufferWrite( idTable, sizeof( int32_t ) * numSequences );

	delete[] idTable;

	return true;
}

/*
-------------------------
SaveSequences
-------------------------
*/

int CIcarus::SaveSequences( void )
{
	//Save out a listing of all the used sequences by ID
	SaveSequenceIDTable();

	//Save all the information in order
	sequence_l::iterator	sqi;
	STL_ITERATE( sqi, m_sequences )
	{
		(*sqi)->Save();
	}

	return true;
}

/*
-------------------------
SaveSequencers
-------------------------
*/

int CIcarus::SaveSequencers( void )
{
	//Save out the number of sequences to follow
	int		numSequencers = m_sequencers.size();

	BufferWrite( &numSequencers, sizeof( numSequencers ) );

	//The sequencers are then saved
	sequencer_l::iterator	si;
	STL_ITERATE( si, m_sequencers )
	{
		(*si)->Save();
	}

	return true;
}

/*
-------------------------
SaveSignals
-------------------------
*/

int CIcarus::SaveSignals( void )
{
	int	numSignals = m_signals.size();

	BufferWrite( &numSignals, sizeof( numSignals ) );

	signal_m::iterator	si;
	STL_ITERATE( si, m_signals )
	{
		const char *name = ((*si).first).c_str();

		//Make sure this is a valid string
		assert( ( name != NULL ) && ( name[0] != '\0' ) );

		int length = strlen( name ) + 1;

		//Save out the string size
		BufferWrite( &length, sizeof( length ) );

		//Write out the string
		BufferWrite( (void *) name, length );
	}

	return true;
}

/*
-------------------------
The buffer the whole of ICARUS is written into and read out of

ONE CHUNK INSTEAD OF FORTY-FIVE, and the reason is not tidiness. Academy
already worked this way; Outcast wrote a separately identified chunk per
object, and while those identifiers look like they would help a corrupt save
name its own fault, nothing ever read them for that - the reader asked for the
identifier it expected next and got an error if it was absent, which a linear
buffer reports just as well by running out.

What the identifiers did cost is real: forty-five of them across a hundred and
two call sites, all of which had to agree between the two games before the four
files could become one copy. See ARC-24.

THE FLUSH PATH IS THE ONLY SUBTLETY. A buffer that fills mid-write is written
out as a further ISEQ chunk and reset, and the reader pulls the next ISEQ when
it runs past the end of the one it has. So the format is "one or more ISEQ
chunks, read in order", not "exactly one".
-------------------------
*/

void CIcarus::DestroyBuffer()
{
	if ( m_byBuffer )
	{
		IGameInterface::GetGame()->Free( m_byBuffer );
		m_byBuffer = NULL;
	}
}

void CIcarus::CreateBuffer()
{
	DestroyBuffer();
	m_byBuffer = (unsigned char *)IGameInterface::GetGame()->Malloc( MAX_BUFFER_SIZE );
	m_ulBufferCurPos = 0;

	// AND THE READ CURSOR TOO, which Academy's copy does only in its
	// constructor. A second load in one session therefore started reading at
	// wherever the first one stopped. The same line goes into Academy in this
	// commit, so that the two copies stay identical.
	m_ulBytesRead = 0;
	m_ulBufferSize = 0;
	m_bBufferBroken = false;
}

void CIcarus::BufferWrite( void *pSrcData, unsigned long ulNumBytesToWrite )
{
	if ( !pSrcData )
		return;

	// ONE WRITE BIGGER THAN THE WHOLE BUFFER was copied past its end: the flush
	// below empties the buffer, and an assert that release builds do not have
	// was all that stood between the copy and the heap (FND-42).
	if ( ulNumBytesToWrite > MAX_BUFFER_SIZE )
	{
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "BufferWrite: %lu bytes do not fit in a %d-byte save buffer; this save is broken\n", ulNumBytesToWrite, (int)MAX_BUFFER_SIZE );
		m_bBufferBroken = true;
		return;
	}

	// Make sure we have enough space in the buffer to write to.
	if ( MAX_BUFFER_SIZE - m_ulBufferCurPos < ulNumBytesToWrite )
	{	// Write out the buffer with all our collected data so far...
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "BufferWrite: Out of buffer space, Flushing." );

		df3::SavedGameHelper saved_game(
			IGameInterface::GetGame()->get_saved_game_file());

		saved_game.write_chunk(
			INT_ID('I', 'S', 'E', 'Q'),
			m_byBuffer,
			static_cast<int>(m_ulBufferCurPos));

		m_ulBufferCurPos = 0;	//reset buffer
	}

	memcpy( m_byBuffer + m_ulBufferCurPos, pSrcData, ulNumBytesToWrite );
	m_ulBufferCurPos += ulNumBytesToWrite;
}

void CIcarus::BufferRead( void *pDstBuff, unsigned long ulNumBytesToRead )
{
	if ( !pDstBuff )
		return;

	// AGAINST THE DATA, NOT AGAINST THE BUFFER. The test was against
	// MAX_BUFFER_SIZE, so a read past the end of a short ISEQ chunk returned
	// whatever Malloc left in the rest of the buffer, and a chunk that failed
	// to come in was reported and then read anyway. A broken load now reads
	// zeros and Load returns false (FND-42).
	if ( m_bBufferBroken )
	{
		memset( pDstBuff, 0, ulNumBytesToRead );
		return;
	}

	if ( ulNumBytesToRead > m_ulBufferSize - m_ulBytesRead )
	{// The writer flushed here because this item did not fit: read in the next block.
		df3::SavedGameHelper saved_game(
			IGameInterface::GetGame()->get_saved_game_file());

		saved_game.read_chunk(
			INT_ID('I', 'S', 'E', 'Q'));

		const unsigned char* sg_buffer_data = static_cast<const unsigned char*>(
			saved_game.get_buffer_data());

		int sg_buffer_size = saved_game.get_buffer_size();

		if (sg_buffer_size < 0 || static_cast<size_t>(sg_buffer_size) > MAX_BUFFER_SIZE || ulNumBytesToRead > static_cast<unsigned long>(sg_buffer_size))
		{
			IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "BufferRead: the next ISEQ block is %d bytes and %lu are wanted; this save is broken\n", sg_buffer_size, ulNumBytesToRead );
			m_bBufferBroken = true;
			memset( pDstBuff, 0, ulNumBytesToRead );
			return;
		}

		std::uninitialized_copy_n(
			sg_buffer_data,
			sg_buffer_size,
			m_byBuffer);

		m_ulBufferSize = static_cast<unsigned long>(sg_buffer_size);
		m_ulBytesRead = 0;	//reset buffer
	}

	memcpy( pDstBuff, m_byBuffer + m_ulBytesRead, ulNumBytesToRead );
	m_ulBytesRead += ulNumBytesToRead;
}

void CIcarus::BufferBreak( const char *why )
{
	IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "ICARUS save: %s; this save is broken\n", why );
	m_bBufferBroken = true;
}

bool CIcarus::SavedMemberFits( int id, int size )
{
	switch ( id )
	{
	case TK_INT:
	case TK_FLOAT:
	case ID_RANDOM:
		return size >= 4;
	case TK_VECTOR:
	case TK_VECTOR_START:
		return size >= (int)sizeof( vec3_t );
	default:
		return size >= 0;
	}
}

bool CIcarus::BufferReadString( char *dst, int dstSize )
{
	int length = 0;

	BufferRead( &length, sizeof( length ) );

	if ( m_bBufferBroken || length <= 0 || length > dstSize )
	{
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "BufferReadString: a %d-byte string for a %d-byte buffer; this save is broken\n", length, dstSize );
		m_bBufferBroken = true;
		dst[0] = '\0';
		return false;
	}

	BufferRead( dst, (unsigned long)length );

	if ( m_bBufferBroken || dst[length - 1] != '\0' )
	{
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "BufferReadString: a string that does not end in a zero; this save is broken\n" );
		m_bBufferBroken = true;
		dst[0] = '\0';
		return false;
	}

	return true;
}

/*
-------------------------
Save
-------------------------
*/

int CIcarus::Save( void )
{
	// Allocate the temporary buffer.
	CreateBuffer();

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	//Save out a ICARUS save block header with the ICARUS version
	double	version = ICARUS_VERSION;

	saved_game.write_chunk<double>(
		INT_ID('I', 'C', 'A', 'R'),
		version);

	//Save out the signals
	if ( SaveSignals() == false )
	{
		DestroyBuffer();
		return false;
	}

	//Save out the sequences
	if ( SaveSequences() == false )
	{
		DestroyBuffer();
		return false;
	}

	//Save out the sequencers
	if ( SaveSequencers() == false )
	{
		DestroyBuffer();
		return false;
	}

	if ( m_bBufferBroken )
	{
		DestroyBuffer();
		return false;
	}

	// Write out the buffer with all our collected data.
	saved_game.write_chunk(
		INT_ID('I', 'S', 'E', 'Q'),
		m_byBuffer,
		static_cast<int>(m_ulBufferCurPos));

	// De-allocate the temporary buffer.
	DestroyBuffer();

	return true;
}

/*
-------------------------
LoadSignals
-------------------------
*/

int CIcarus::LoadSignals( void )
{
	int numSignals = 0;

	BufferRead( &numSignals, sizeof( numSignals ) );

	if ( numSignals < 0 )
	{
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "LoadSignals: %d signals\n", numSignals );
		return false;
	}

	for ( int i = 0; i < numSignals; i++ )
	{
		// The length came from the save and went straight into a 1024-byte
		// array on the stack; the string was not required to end (FND-40).
		char	buffer[1024];

		if ( !BufferReadString( buffer, sizeof( buffer ) ) )
		{
			return false;
		}

		//Turn it on and add it to the system
		Signal( buffer );
	}

	return true;
}

/*
-------------------------
LoadSequence
-------------------------
*/

int CIcarus::LoadSequence( void )
{
	CSequence	*sequence = GetSequence();

	//Load the sequence back in
	sequence->Load();

	//If this sequence had a higher GUID than the current, save it
	if ( sequence->GetID() > m_GUID )
		m_GUID = sequence->GetID();

	return true;
}

/*
-------------------------
LoadSequence
-------------------------
*/

int CIcarus::LoadSequences( void )
{
	CSequence	*sequence;
	int			numSequences = 0;

	//Get the number of sequences to read in
	BufferRead( &numSequences, sizeof( numSequences ) );

	// THE COUNT COMES FROM THE SAVE. A negative one made new[] throw, and every
	// early return below leaked the table (FND-41).
	if ( m_bBufferBroken || numSequences < 0 || numSequences > (int)( MAX_BUFFER_SIZE / sizeof( int ) ) )
	{
		BufferBreak( "the sequence count is out of range" );
		return false;
	}

	std::vector<int> idTable( numSequences > 0 ? numSequences : 1 );

	//Load the sequencer ID table
	if ( numSequences > 0 )
	{
		BufferRead( idTable.data(), sizeof( int ) * numSequences );
	}

	//First pass, allocate all container sequences and give them their proper IDs
	if ( AllocateSequences( numSequences, idTable.data() ) == false )
	{
		BufferBreak( "the sequences could not be allocated" );
		return false;
	}

	//Second pass, load all sequences
	for ( int i = 0; i < numSequences; i++ )
	{
		//Get the proper sequence for this load
		if ( ( sequence = GetSequence( idTable[i] ) ) == NULL )
		{
			BufferBreak( "a sequence ID that is not in the table" );
			return false;
		}

		//Load the sequence
		if ( ( sequence->Load() ) == false )
		{
			BufferBreak( "a sequence that did not load" );
			return false;
		}
	}

	return true;
}

/*
-------------------------
LoadSequencers
-------------------------
*/

int CIcarus::LoadSequencers( void )
{
	CSequencer	*sequencer;
	int			numSequencers = 0;

	//Get the number of sequencers to load
	BufferRead( &numSequencers, sizeof( numSequencers ) );

	if ( numSequencers < 0 )
	{
		BufferBreak( "the sequencer count is negative" );
		return false;
	}

	//Load all sequencers
	for ( int i = 0; i < numSequencers; i++ )
	{
		//NOTENOTE: The ownerID will be replaced in the loading process
		if ( ( sequencer = GetSequencer( -1 ) ) == NULL )
			return false;

		if ( sequencer->Load() == false )
			return false;
	}

	return true;
}

/*
-------------------------
Load
-------------------------
*/

int CIcarus::Load( void )
{
	CreateBuffer();

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	//Clear out any old information
	Free();

	//Check to make sure we're at the ICARUS save block
	double	version = 0.0;

	saved_game.read_chunk<double>(
		INT_ID('I', 'C', 'A', 'R'),
		version);

	//Versions must match!
	if ( version != ICARUS_VERSION )
	{
		DestroyBuffer();
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "save game data contains outdated ICARUS version information!\n");
		return false;
	}

	// Read into the buffer all our data.
	saved_game.read_chunk(
		INT_ID('I','S','E','Q'));

	const unsigned char* sg_buffer_data = static_cast<const unsigned char*>(
		saved_game.get_buffer_data());

	int sg_buffer_size = saved_game.get_buffer_size();

	if (sg_buffer_size < 0 || static_cast<size_t>(sg_buffer_size) > MAX_BUFFER_SIZE)
	{
		DestroyBuffer();
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "invalid ISEQ length: %d bytes\n", sg_buffer_size);
		return false;
	}

	std::uninitialized_copy_n(
		sg_buffer_data,
		sg_buffer_size,
		m_byBuffer);

	m_ulBufferSize = static_cast<unsigned long>(sg_buffer_size);

	//Load all signals
	if ( LoadSignals() == false )
	{
		DestroyBuffer();
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "failed to load signals from save game!\n");
		return false;
	}

	//Load in all sequences
	if ( LoadSequences() == false )
	{
		DestroyBuffer();
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "failed to load sequences from save game!\n");
		return false;
	}

	//Load in all sequencers
	if ( LoadSequencers() == false )
	{
		DestroyBuffer();
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "failed to load sequencers from save game!\n");
		return false;
	}

	// De-allocate the temporary buffer.
	if ( m_bBufferBroken )
	{
		DestroyBuffer();
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "the ICARUS part of this save is broken\n" );
		return false;
	}

	DestroyBuffer();

	return true;
}

/*
-------------------------
Signal
-------------------------
*/

void CIcarus::Signal( const char *identifier )
{
	m_signals[ identifier ] = 1;
}

/*
-------------------------
CheckSignal
-------------------------
*/

bool CIcarus::CheckSignal( const char *identifier )
{
	signal_m::iterator	smi;

	smi = m_signals.find( identifier );

	if ( smi == m_signals.end() )
		return false;

	return true;
}

/*
-------------------------
ClearSignal
-------------------------
*/

void CIcarus::ClearSignal( const char *identifier )
{
	m_signals.erase( identifier );
}

/*
-------------------------
The interface, by number

Eight members of IIcarusInterface, and seven of them are a lookup followed by
the call the game already makes through its two raw pointers. They are written
here now, before anything calls them, so that the entity can stop holding those
pointers in a later step without that step also having to invent the machinery.

Read them beside CIcarus::Run, ::Update, ::IsRunning and ::Completed in the
other game: the bodies are the same ones with the CIcarus* argument dropped,
because Outcast's classes never took it.
-------------------------
*/

CSequencer *CIcarus::FindSequencer( int icarusID )
{
	sequencer_m::iterator it = m_sequencerMap.find( icarusID );

	if ( it == m_sequencerMap.end() )
		return NULL;

	return (*it).second;
}

int CIcarus::GetIcarusID( int gameID )
{
	CSequencer *sequencer = GetSequencer( gameID );

	if ( sequencer == NULL )
		return ICARUS_INVALID;

	return sequencer->GetID();
}

void CIcarus::DeleteIcarusID( int &icarusID )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer != NULL )
	{
		CTaskManager *taskManager = sequencer->GetTaskManager();
		if ( taskManager && taskManager->IsResident() )
		{
			// ITS SCRIPT IS STILL RUNNING. A task freed its own entity (or an
			// affect it ran did), and the task manager's Go is below us on the
			// stack. Outcast freed it anyway - a use-after-free under the running
			// task; Academy refused, the entity was freed regardless, and the
			// orphan stayed in m_sequencers with the old slot as its owner: never
			// updated, saved, and on load linked to whatever entity had the slot
			// by then. Now it leaves the lists at once - nothing finds, runs or
			// saves it - its manager stops, and ReapDoomed frees it once that
			// Update has returned (FND-35).
			m_sequencers.remove( sequencer );
			m_sequencerMap.erase( sequencer->GetID() );
			taskManager->Orphan();
			m_doomed.push_back( sequencer );
		}
		else
		{
			DeleteSequencer( sequencer );
		}
	}

	// By reference, and that is the whole point of the signature: the caller's
	// copy of the number stops being a way back to anything.
	icarusID = ICARUS_INVALID;
}

// A doomed sequencer is out of both lists already; DeleteSequencer's removals
// find nothing and the freeing is the same.
void CIcarus::DestroySequencer( CSequencer *sequencer )
{
	DeleteSequencer( sequencer );
}

void CIcarus::ReapDoomed( bool force )
{
	for ( sequencer_l::iterator it = m_doomed.begin(); it != m_doomed.end(); )
	{
		CTaskManager *taskManager = (*it)->GetTaskManager();
		if ( !force && taskManager && taskManager->IsResident() )
		{
			++it;
			continue;
		}
		CSequencer *sequencer = *it;
		it = m_doomed.erase( it );
		DestroySequencer( sequencer );
	}
}

int CIcarus::Run( int icarusID, char *buffer, long length )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer == NULL )
	{
		// SEQ_FAILED AND NOT ICARUS_INVALID, AND THE DIFFERENCE IS THE WHOLE
		// COMMENT. Two conventions meet in this one return and they disagree
		// about which value means trouble:
		//
		//   SEQ_OK is the first enumerator, so success is ZERO, and this
		//   game's only caller tests against SEQ_OK, which is zero.
		//   ICARUS_INVALID is also ZERO.
		//
		// So returning ICARUS_INVALID for "there is no sequencer behind this
		// number" told the caller the script had run. Not a crash and not a
		// message - a script silently not running and the engine saying it
		// did, which is the quietest failure this interface could produce.
		// Found by asking what a mutation of FindSequencer would do, before
		// writing the mutation.
		return CSequencer::SEQ_FAILED;
	}

	return sequencer->Run( buffer, length );
}

int CIcarus::Update( int icarusID )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer == NULL )
		return -1;

	const int ret = sequencer->GetTaskManager()->Update();

	if ( !m_doomed.empty() )
	{
		ReapDoomed( false );
	}

	return ret;
}

int CIcarus::IsRunning( int icarusID )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer == NULL )
		return false;

	// False for "no sequencer" as well as for "sequencer with nothing queued",
	// and the two are deliberately the same answer: the game asks this today
	// as ( !ent->taskManager || !ent->taskManager->IsRunning() ), which slurs
	// exactly those two cases together on purpose.
	return sequencer->GetTaskManager()->IsRunning();
}

void CIcarus::Completed( int icarusID, int taskID )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer == NULL )
		return;

	sequencer->GetTaskManager()->Completed( taskID );
}

void CIcarus::Precache( char *buffer, long length )
{
	// A LOUD REFUSAL, AND IT IS UNREACHABLE, WHICH IS WHY IT CAN BE LOUD.
	//
	// Precache is pure virtual on IIcarusInterface, so implementing the
	// interface obliges this game to define it. It must not quietly do
	// nothing: the walk this belongs to is the one that registers every sound,
	// roff and nested script a script names, and Outcast has never had it. The
	// measurement is done - the worst JK2 level asks for 88 of the 380 sound
	// slots - but the budget is shared and what a real JK2 map occupies before
	// scripts is still unmeasured, so the decision is that the walk stays off
	// until a lane loads a real map with it on. See
	// claude/DF3-Icarus-Merge-Measured.md, section 11.
	//
	// Nothing in this game calls it. If that ever stops being true, this line
	// is how the run says so, instead of a level quietly missing its sounds.
	Com_Error( ERR_FATAL,
			   "CIcarus::Precache was reached. Outcast has no precache "
			   "walk yet, and turning one on is a decision with a measured "
			   "cost - see section 11 of the merge document. This is not a "
			   "crash to work around: something new is calling Precache." );
}
