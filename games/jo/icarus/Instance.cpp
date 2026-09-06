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
#include "instance.h"

#include <assert.h>
#include "qcommon/df3_saved_game_helper.h"
#include "icarus/IcarusInterface.h"

// The one instance in this process. Outcast builds it through
// ICARUS_Instance::Create and hands it around as the global iICARUS in
// g_ICARUS.cpp; this pointer is that same object, remembered so that the
// interface's static getter can answer without inventing a second
// construction path. GetIcarus therefore NEVER constructs in this game - it
// answers with what Create made, or with nothing - which is enough for both
// callers: the game asks with constructIfNecessary false exactly where the
// other game does, to avoid building an interpreter just to tear one down.
static ICARUS_Instance *s_instance = NULL;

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

ICARUS_Instance::ICARUS_Instance( void )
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

}

ICARUS_Instance::~ICARUS_Instance( void )
{
}

/*
-------------------------
Create
-------------------------
*/

ICARUS_Instance *ICARUS_Instance::Create( void )
{
	ICARUS_Instance *instance = new ICARUS_Instance;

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

int ICARUS_Instance::Free( void )
{
	sequencer_l::iterator	sri;

	//Delete any residual sequencers
	STL_ITERATE( sri, m_sequencers )
	{
		delete (*sri);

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

int ICARUS_Instance::Delete( void )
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

CSequencer *ICARUS_Instance::GetSequencer( int ownerID )
{
	CSequencer		*sequencer = CSequencer::Create();
	CTaskManager	*taskManager = CTaskManager::Create();

	sequencer->Init( ownerID, taskManager, this );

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

void ICARUS_Instance::DeleteSequencer( CSequencer *sequencer )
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

	sequencer->Free();
	delete sequencer;

#ifdef _DEBUG

	m_DEBUG_NumSequencerFreed++;

#endif

}

/*
-------------------------
GetSequence
-------------------------
*/

CSequence *ICARUS_Instance::GetSequence( void )
{
	CSequence	*sequence = CSequence::Create();

	//Assign the GUID
	sequence->SetID( m_GUID++ );
	sequence->SetOwner( this );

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

CSequence *ICARUS_Instance::GetSequence( int id )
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

void ICARUS_Instance::DeleteSequence( CSequence *sequence )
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

int ICARUS_Instance::AllocateSequences( int numSequences, int *idTable )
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

int ICARUS_Instance::SaveSequenceIDTable( void )
{
	//Save out the number of sequences to follow
	int		numSequences = m_sequences.size();

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	saved_game.write_chunk<int32_t>(
		INT_ID('#', 'S', 'E', 'Q'),
		numSequences);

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

	saved_game.write_chunk<int32_t>(
		INT_ID('S', 'Q', 'T', 'B'),
		idTable,
		numSequences);

	delete[] idTable;

	return true;
}

/*
-------------------------
SaveSequences
-------------------------
*/

int ICARUS_Instance::SaveSequences( void )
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

int ICARUS_Instance::SaveSequencers( void )
{
	//Save out the number of sequences to follow
	int		numSequencers = m_sequencers.size();

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	saved_game.write_chunk<int32_t>(
		INT_ID('#', 'S', 'Q', 'R'),
		numSequencers);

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

int ICARUS_Instance::SaveSignals( void )
{
	int	numSignals = m_signals.size();

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	saved_game.write_chunk<int32_t>(
		INT_ID('I', 'S', 'I', 'G'),
		numSignals);

	signal_m::iterator	si;
	STL_ITERATE( si, m_signals )
	{
		const char *name = ((*si).first).c_str();

		//Make sure this is a valid string
		assert( ( name != NULL ) && ( name[0] != '\0' ) );

		int length = strlen( name ) + 1;

		//Save out the string size
		saved_game.write_chunk<int32_t>(
			INT_ID('S', 'I', 'G', '#'),
			length);

		//Write out the string
		saved_game.write_chunk(
			INT_ID('S', 'I', 'G', 'N'),
			name,
			length);
	}

	return true;
}

/*
-------------------------
Save
-------------------------
*/

int ICARUS_Instance::Save( void )
{
	//Save out a ICARUS save block header with the ICARUS version
	double	version = ICARUS_VERSION;

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	saved_game.write_chunk<double>(
		INT_ID('I', 'C', 'A', 'R'),
		version);

	//Save out the signals
	if ( SaveSignals() == false )
		return false;

	//Save out the sequences
	if ( SaveSequences() == false )
		return false;

	//Save out the sequencers
	if ( SaveSequencers() == false )
		return false;

	saved_game.write_chunk<double>(
		INT_ID('I', 'E', 'N', 'D'),
		version);

	return true;
}

/*
-------------------------
LoadSignals
-------------------------
*/

int ICARUS_Instance::LoadSignals( void )
{
	int numSignals = 0;

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	saved_game.read_chunk<int32_t>(
		INT_ID('I', 'S', 'I', 'G'),
		numSignals);

	for ( int i = 0; i < numSignals; i++ )
	{
		char	buffer[1024];
		int		length = 0;

		//Get the size of the string
		saved_game.read_chunk<int32_t>(
			INT_ID('S', 'I', 'G', '#'),
			length);

		assert( length < (int)sizeof( buffer ) );

		//Get the string
		saved_game.read_chunk(
			INT_ID('S', 'I', 'G', 'N'),
			buffer,
			length);

		//Turn it on and add it to the system
		Signal( (const char *) &buffer );
	}

	return true;
}

/*
-------------------------
LoadSequence
-------------------------
*/

int ICARUS_Instance::LoadSequence( void )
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

int ICARUS_Instance::LoadSequences( void )
{
	CSequence	*sequence;
	int			numSequences = 0;

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	//Get the number of sequences to read in
	saved_game.read_chunk<int32_t>(
		INT_ID('#', 'S', 'E', 'Q'),
		numSequences);

	int	*idTable = new int[ numSequences ];

	if ( idTable == NULL )
		return false;

	//Load the sequencer ID table
	saved_game.read_chunk<int32_t>(
		INT_ID('S', 'Q', 'T', 'B'),
		idTable,
		numSequences);

	//First pass, allocate all container sequences and give them their proper IDs
	if ( AllocateSequences( numSequences, idTable ) == false )
		return false;

	//Second pass, load all sequences
	for ( int i = 0; i < numSequences; i++ )
	{
		//Get the proper sequence for this load
		if ( ( sequence = GetSequence( idTable[i] ) ) == NULL )
			return false;

		//Load the sequence
		if ( ( sequence->Load() ) == false )
			return false;
	}

	//Free the idTable
	delete[] idTable;

	return true;
}

/*
-------------------------
LoadSequencers
-------------------------
*/

int ICARUS_Instance::LoadSequencers( void )
{
	CSequencer	*sequencer;
	int			numSequencers = 0;

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	//Get the number of sequencers to load
	saved_game.read_chunk<int32_t>(
		INT_ID('#', 'S', 'Q', 'R'),
		numSequencers);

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

int ICARUS_Instance::Load( void )
{
	//Clear out any old information
	Free();

	//Check to make sure we're at the ICARUS save block
	double	version = 0.0;

	df3::SavedGameHelper saved_game(
		IGameInterface::GetGame()->get_saved_game_file());

	saved_game.read_chunk<double>(
		INT_ID('I', 'C', 'A', 'R'),
		version);

	//Versions must match!
	if ( version != ICARUS_VERSION )
	{
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "save game data contains outdated ICARUS version information!\n");
		return false;
	}

	//Load all signals
	if ( LoadSignals() == false )
	{
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "failed to load signals from save game!\n");
		return false;
	}

	//Load in all sequences
	if ( LoadSequences() == false )
	{
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "failed to load sequences from save game!\n");
		return false;
	}

	//Load in all sequencers
	if ( LoadSequencers() == false )
	{
		IGameInterface::GetGame()->DebugPrint( IGameInterface::WL_ERROR, "failed to load sequencers from save game!\n");
		return false;
	}

	saved_game.read_chunk<double>(
		INT_ID('I', 'E', 'N', 'D'),
		version);

	return true;
}

/*
-------------------------
Signal
-------------------------
*/

void ICARUS_Instance::Signal( const char *identifier )
{
	m_signals[ identifier ] = 1;
}

/*
-------------------------
CheckSignal
-------------------------
*/

bool ICARUS_Instance::CheckSignal( const char *identifier )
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

void ICARUS_Instance::ClearSignal( const char *identifier )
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

CSequencer *ICARUS_Instance::FindSequencer( int icarusID )
{
	sequencer_m::iterator it = m_sequencerMap.find( icarusID );

	if ( it == m_sequencerMap.end() )
		return NULL;

	return (*it).second;
}

int ICARUS_Instance::GetIcarusID( int gameID )
{
	CSequencer *sequencer = GetSequencer( gameID );

	if ( sequencer == NULL )
		return ICARUS_INVALID;

	return sequencer->GetID();
}

void ICARUS_Instance::DeleteIcarusID( int &icarusID )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer != NULL )
	{
		DeleteSequencer( sequencer );
	}

	// By reference, and that is the whole point of the signature: the caller's
	// copy of the number stops being a way back to anything.
	icarusID = ICARUS_INVALID;
}

int ICARUS_Instance::Run( int icarusID, char *buffer, long length )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer == NULL )
	{
		// SEQ_FAILED AND NOT ICARUS_INVALID, AND THE DIFFERENCE IS THE WHOLE
		// COMMENT. Two conventions meet in this one return and they disagree
		// about which value means trouble:
		//
		//   SEQ_OK is the first enumerator, so success is ZERO, and this
		//   game's only caller asks S_FAILED(a), which is (a != SEQ_OK).
		//   ICARUS_INVALID is also ZERO.
		//
		// So returning ICARUS_INVALID for "there is no sequencer behind this
		// number" told the caller the script had run. Not a crash and not a
		// message - a script silently not running and the engine saying it
		// did, which is the quietest failure this interface could produce.
		// Found by asking what a mutation of FindSequencer would do, before
		// writing the mutation.
		return SEQ_FAILED;
	}

	return sequencer->Run( buffer, length );
}

int ICARUS_Instance::Update( int icarusID )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer == NULL )
		return -1;

	return sequencer->GetTaskManager()->Update();
}

int ICARUS_Instance::IsRunning( int icarusID )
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

void ICARUS_Instance::Completed( int icarusID, int taskID )
{
	CSequencer *sequencer = FindSequencer( icarusID );

	if ( sequencer == NULL )
		return;

	sequencer->GetTaskManager()->Completed( taskID );
}

void ICARUS_Instance::Precache( char *buffer, long length )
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
			   "ICARUS_Instance::Precache was reached. Outcast has no precache "
			   "walk yet, and turning one on is a decision with a measured "
			   "cost - see section 11 of the merge document. This is not a "
			   "crash to work around: something new is calling Precache." );
}
