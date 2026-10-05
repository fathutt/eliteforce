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

// IcarusImplementation.cpp

#include <memory>
#include <vector>
#include "StdAfx.h"
#include "icarus/IcarusInterface.h"
#include "IcarusImplementation.h"

#include "icarus/blockstream.h"
#include "icarus/sequence.h"
#include "icarus/taskmanager.h"
#include "icarus/sequencer.h"

#include "core/q_shared.h"
#include "core/qcommon.h"
#include "core/saved_game_helper.h"

#define STL_ITERATE( a, b )		for ( a = b.begin(); a != b.end(); ++a )
#define STL_INSERT( a, b )		a.insert( a.end(), b );



//////////////////////////////////////////////////////////////////////////////////////////////////////////
//
// required implementation of CIcarusInterface

IIcarusInterface* IIcarusInterface::GetIcarus(int flavor,bool constructIfNecessary)
{
	if(!CIcarus::s_instances && constructIfNecessary)
	{
		CIcarus::s_flavorsAvailable = IGameInterface::s_IcarusFlavorsNeeded;
		if (!CIcarus::s_flavorsAvailable)
		{
			return NULL;
		}
		CIcarus::s_instances = new CIcarus*[CIcarus::s_flavorsAvailable];
		for (int index = 0; index < CIcarus::s_flavorsAvailable; index++)
		{
			CIcarus::s_instances[index] = new CIcarus(index);
			//OutputDebugString( "ICARUS flavor successfully created\n" );
		}
	}

	if(flavor >= CIcarus::s_flavorsAvailable || !CIcarus::s_instances )
	{
		return NULL;
	}
	return CIcarus::s_instances[flavor];
}

void IIcarusInterface::DestroyIcarus()
{
	for(int index = 0; index < CIcarus::s_flavorsAvailable; index++)
	{
		delete CIcarus::s_instances[index];
	}
	delete[] CIcarus::s_instances;
	CIcarus::s_instances = NULL;
	CIcarus::s_flavorsAvailable = 0;
}

IIcarusInterface::~IIcarusInterface()
{
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////
//
// CIcarus


int CIcarus::s_flavorsAvailable = 0;

CIcarus** CIcarus::s_instances = NULL;

CIcarus::CIcarus(int flavor) :
	m_flavor(flavor), m_nextSequencerID(0)
{

	m_GUID = 0;

#ifdef _DEBUG

	m_DEBUG_NumSequencerAlloc		= 0;
	m_DEBUG_NumSequencerFreed		= 0;
	m_DEBUG_NumSequencerResidual	= 0;

	m_DEBUG_NumSequenceAlloc	= 0;
	m_DEBUG_NumSequenceFreed	= 0;
	m_DEBUG_NumSequenceResidual	= 0;

#endif

	m_ulBufferCurPos = 0;
	m_ulBytesRead = 0;
	m_byBuffer = NULL;
}

CIcarus::~CIcarus()
{
	Delete();
}

void CIcarus::Delete( void )
{

	Free();

#ifdef _DEBUG

	Com_Printf( "ICARUS Instance Debug Info:\n" );
	Com_Printf( "---------------------------\n" );
	Com_Printf( "Sequencers Allocated:\t%d\n", m_DEBUG_NumSequencerAlloc );
	Com_Printf( "Sequencers Freed:\t\t%d\n", m_DEBUG_NumSequencerFreed );
	Com_Printf( "Sequencers Residual:\t%d\n\n", m_DEBUG_NumSequencerResidual );
	Com_Printf( "Sequences Allocated:\t%d\n", m_DEBUG_NumSequenceAlloc );
	Com_Printf( "Sequences Freed:\t\t%d\n", m_DEBUG_NumSequenceFreed );
	Com_Printf( "Sequences Residual:\t\t%d\n\n", m_DEBUG_NumSequenceResidual );

#endif
}

void CIcarus::Signal( const char *identifier )
{
	m_signals[ identifier ] = 1;
}

bool CIcarus::CheckSignal( const char *identifier )
{
	signal_m::iterator	smi;

	smi = m_signals.find( identifier );

	if ( smi == m_signals.end() )
		return false;

	return true;
}

void CIcarus::ClearSignal( const char *identifier )
{
	m_signals.erase( identifier );
}

void CIcarus::Free( void )
{
	sequencer_l::iterator	sri;

	// nothing runs at a level's end, so whatever is still doomed goes now
	ReapDoomed( true );

	//Delete any residual sequencers
	STL_ITERATE( sri, m_sequencers )
	{
		(*sri)->Free();

#ifdef _DEBUG

		m_DEBUG_NumSequencerResidual++;

#endif

	}

	m_sequencers.clear();
	m_signals.clear();

	sequence_l::iterator	si;

	//Delete any residual sequences
	STL_ITERATE( si, m_sequences )
	{
		(*si)->Delete();
		delete (*si);

#ifdef _DEBUG

		m_DEBUG_NumSequenceResidual++;

#endif

	}

	m_sequences.clear();

	m_sequencerMap.clear();
}

int CIcarus::GetIcarusID( int gameID )
{
	CSequencer		*sequencer = CSequencer::Create();
	CTaskManager	*taskManager = CTaskManager::Create();

	sequencer->Init( gameID, taskManager );

	taskManager->Init( sequencer );

	STL_INSERT( m_sequencers, sequencer );

	m_sequencerMap[sequencer->GetID()] = sequencer;

#ifdef _DEBUG

	m_DEBUG_NumSequencerAlloc++;

#endif

	return sequencer->GetID();
}

void CIcarus::DeleteIcarusID( int& icarusID )
{
	CSequencer* sequencer = FindSequencer(icarusID);
	if(!sequencer)
	{
		icarusID = -1;
		return;
	}

	m_sequencerMap.erase(icarusID);
	m_sequencers.remove( sequencer );

	CTaskManager	*taskManager = sequencer->GetTaskManager();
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
		taskManager->Orphan();
		m_doomed.push_back( sequencer );
	}
	else
	{
		DestroySequencer( sequencer );
	}

	icarusID = -1;
}

void CIcarus::DestroySequencer( CSequencer *sequencer )
{
	// added 2/12/2 to properly delete blocks that were passed to the task manager
	sequencer->Recall();

	CTaskManager	*taskManager = sequencer->GetTaskManager();
	if ( taskManager )
	{
		taskManager->Free();
		delete taskManager;
	}

	sequencer->Free();

#ifdef _DEBUG

	m_DEBUG_NumSequencerFreed++;

#endif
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

void CIcarus::DeleteSequence( CSequence *sequence )
{
	m_sequences.remove( sequence );

	sequence->Delete();
	delete sequence;

#ifdef _DEBUG

	m_DEBUG_NumSequenceFreed++;

#endif
}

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

void CIcarus::Precache(char* buffer, long length)
{
	IGameInterface* game = IGameInterface::GetGame(m_flavor);
	CBlockStream	stream;
	CBlockMember	*blockMember;
	CBlock			block;

	if ( stream.Open( buffer, length ) == 0 )
		return;

	const char	*sVal1, *sVal2;

	//Now iterate through all blocks of the script, searching for keywords
	while ( stream.BlockAvailable() )
	{
		//Get a block
		if ( stream.ReadBlock( &block ) == 0 )
			return;

		//Determine what type of block this is
		switch( block.GetBlockID() )
		{
		case ID_CAMERA:	// to cache ROFF files
			{
				float f = *(float *) block.GetMemberData( 0 );

				if (f == TYPE_PATH)
				{
					sVal1 = (const char *) block.GetMemberData( 1 );

					game->PrecacheRoff(sVal1);
				}
			}
			break;

		case ID_PLAY:	// to cache ROFF files

			sVal1 = (const char *) block.GetMemberData( 0 );

			if (!Q_stricmp(sVal1,"PLAY_ROFF"))
			{
				sVal1 = (const char *) block.GetMemberData( 1 );

				game->PrecacheRoff(sVal1);
			}
			break;

		//Run commands
		case ID_RUN:
			sVal1 = (const char *) block.GetMemberData( 0 );
			game->PrecacheScript( sVal1 );
			break;

		case ID_SOUND:
			sVal1 = (const char *) block.GetMemberData( 1 );	//0 is channel, 1 is filename
			game->PrecacheSound(sVal1);
			break;

		case ID_SET:
			blockMember = block.GetMember( 0 );

			//NOTENOTE: This will not catch special case get() inlines! (There's not really a good way to do that)

			//Make sure we're testing against strings
			if ( blockMember->GetID() == TK_STRING )
			{
				sVal1 = (const char *) block.GetMemberData( 0 );
				sVal2 = (const char *) block.GetMemberData( 1 );

				game->PrecacheFromSet( sVal1 , sVal2);
			}
			break;

		default:
			break;
		}

		//Clean out the block for the next pass
		block.Free();
	}

	//All done
	stream.Free();
}

CSequencer* CIcarus::FindSequencer(int sequencerID)
{
	sequencer_m::iterator mi = m_sequencerMap.find( sequencerID );

	if ( mi == m_sequencerMap.end() )
		return NULL;

	return (*mi).second;
}

int CIcarus::Run(int icarusID, char* buffer, long length)
{
	CSequencer* sequencer = FindSequencer(icarusID);
	if(sequencer)
	{
		return sequencer->Run(buffer, length);
	}

	// SEQ_FAILED AND NOT ICARUS_INVALID - Outcast's copy of this function
	// already says why at length, and this is the same defect on the other
	// side. Two conventions meet in one return and disagree about which value
	// means trouble: SEQ_OK is the first enumerator, so success is ZERO, and
	// ICARUS_INVALID is also ZERO. Returning ICARUS_INVALID for "there is no
	// sequencer behind this number" told the caller the script had run.
	return CSequencer::SEQ_FAILED;
}

int CIcarus::SaveSequenceIDTable()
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

	//game->WriteSaveData( INT_ID('S','Q','T','B'), idTable, sizeof( int ) * numSequences );
	BufferWrite( idTable, sizeof( int ) * numSequences );

	delete[] idTable;

	return true;
}

int CIcarus::SaveSequences()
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

int CIcarus::SaveSequencers()
{
	//Save out the number of sequences to follow
	int		numSequencers = m_sequencers.size();
	BufferWrite( &numSequencers, sizeof( numSequencers ) );

	//The sequencers are then saved
	int sequencessaved = 0;
	sequencer_l::iterator	si;
	STL_ITERATE( si, m_sequencers )
	{
		(*si)->Save();
		sequencessaved++;
	}

	assert( sequencessaved == numSequencers );

	return true;
}

int CIcarus::SaveSignals()
{
	int	numSignals = m_signals.size();

	//game->WriteSaveData( INT_ID('I','S','I','G'), &numSignals, sizeof( numSignals ) );
	BufferWrite( &numSignals, sizeof( numSignals ) );

	signal_m::iterator	si;
	STL_ITERATE( si, m_signals )
	{
		//game->WriteSaveData( INT_ID('I','S','I','G'), &numSignals, sizeof( numSignals ) );
		const char *name = ((*si).first).c_str();

		int length = strlen( name ) + 1;

		//Save out the string size
		BufferWrite( &length, sizeof( length ) );

		//Write out the string
		BufferWrite( (void *) name, length );
	}

	return true;
}

int CIcarus::Save()
{
	// Allocate the temporary buffer.
	CreateBuffer();

	IGameInterface* game = IGameInterface::GetGame(m_flavor);

	df3::SavedGameHelper saved_game(
		game->get_saved_game_file());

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

int CIcarus::LoadSignals()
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

int CIcarus::LoadSequence()
{
	CSequence	*sequence = GetSequence();

	//Load the sequence back in
	sequence->Load();

	//If this sequence had a higher GUID than the current, save it
	if ( sequence->GetID() > m_GUID )
		m_GUID = sequence->GetID();

	return true;
}

int CIcarus::LoadSequences()
{
	CSequence	*sequence;
	int			numSequences;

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

int CIcarus::LoadSequencers()
{
	CSequencer	*sequencer;
	int			numSequencers;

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
		int sequencerID = GetIcarusID(-1);
		if ( ( sequencer = FindSequencer(sequencerID) ) == NULL )
			return false;

		if ( sequencer->Load() == false )
			return false;
	}

	return true;
}

int CIcarus::Load()
{
	CreateBuffer();

	IGameInterface* game = IGameInterface::GetGame(m_flavor);

	df3::SavedGameHelper saved_game(
		game->get_saved_game_file());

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
		game->DebugPrint( IGameInterface::WL_ERROR, "save game data contains outdated ICARUS version information!\n");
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
		game->DebugPrint( IGameInterface::WL_ERROR, "invalid ISEQ length: %d bytes\n", sg_buffer_size);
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
		game->DebugPrint( IGameInterface::WL_ERROR, "failed to load signals from save game!\n");
		return false;
	}

	//Load in all sequences
	if ( LoadSequences() == false )
	{
		DestroyBuffer();
		game->DebugPrint( IGameInterface::WL_ERROR, "failed to load sequences from save game!\n");
		return false;
	}

	//Load in all sequencers
	if ( LoadSequencers() == false )
	{
		DestroyBuffer();
		game->DebugPrint( IGameInterface::WL_ERROR, "failed to load sequencers from save game!\n");
		return false;
	}

	if ( m_bBufferBroken )
	{
		DestroyBuffer();
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "the ICARUS part of this save is broken\n" );
		return false;
	}

	DestroyBuffer();

	return true;
}

int CIcarus::Update(int icarusID)
{
	CSequencer* sequencer = FindSequencer(icarusID);
	if(sequencer)
	{
		const int ret = sequencer->GetTaskManager()->Update();

		if ( !m_doomed.empty() )
		{
			ReapDoomed( false );
		}

		return ret;
	}
	return -1;
}

int CIcarus::IsRunning(int icarusID)
{
	CSequencer* sequencer = FindSequencer(icarusID);
	if(sequencer)
	{
		return sequencer->GetTaskManager()->IsRunning();
	}
	return false;
}

void CIcarus::Completed( int icarusID, int taskID )
{
	CSequencer* sequencer = FindSequencer(icarusID);
	if(sequencer)
	{
		sequencer->GetTaskManager()->Completed(taskID);
	}
}

// Destroy the File Buffer.
void CIcarus::DestroyBuffer()
{
	if ( m_byBuffer )
	{
		IGameInterface::GetGame()->Free( m_byBuffer );
		m_byBuffer = NULL;
	}
}

// Create the File Buffer.
void CIcarus::CreateBuffer()
{
	DestroyBuffer();
	m_byBuffer = (unsigned char *)IGameInterface::GetGame()->Malloc( MAX_BUFFER_SIZE );
	m_ulBufferCurPos = 0;

	// AND THE READ CURSOR TOO, which was only ever zeroed in the constructor.
	// A second load in one session therefore started reading at wherever the
	// first one stopped.
	m_ulBytesRead = 0;
	m_ulBufferSize = 0;
	m_bBufferBroken = false;
}

// Write to a buffer.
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

// Read from a buffer.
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
