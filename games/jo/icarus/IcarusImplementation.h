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

// Outcast's CIcarus - the interpreter instance. See IcarusInterface.h.

#ifndef ICARUSIMPLEMENTATION_DEFINED
#define ICARUSIMPLEMENTATION_DEFINED

#include "blockstream.h"
#include "interface.h"
#include "taskmanager.h"
#include "sequence.h"
#include "sequencer.h"
#include "icarus/IcarusInterface.h"

// Outcast's interpreter instance IS Academy's CIcarus, and from here on it
// carries the name as well as the interface.
//
// Both implement IIcarusInterface, both hand the game a number instead of two
// raw pointers to the interpreter's internals, and both answer the same eight
// verbs by looking a sequencer up in a map. What was left was the name and the
// file it lives in, and a name is not nothing: the two trees are being brought
// to ONE copy of these sources, and the last step before that is that the same
// thing is called the same thing on both sides.
//
// This step changes no behaviour at all - it is a rename and a file move - so
// its oracle is the strongest one this project has: every lane of the bench
// has to stay green without a single edit to the bench.
//
// See claude/DF3-Icarus-Merge-Measured.md, section 12, and ARC-25.
class CIcarus : public IIcarusInterface
{
public:

	typedef std::list< CSequence * >				sequence_l;
	typedef std::list< CSequencer * >			sequencer_l;
	typedef std::map < int, CSequencer * >		sequencer_m;
	typedef std::map < std::string, unsigned char >	signal_m;

	CIcarus( void );
	virtual ~CIcarus( void );

	static	CIcarus *Create( void );
	int Delete( void );

	CSequencer *GetSequencer( int );
	void DeleteSequencer( CSequencer * );

	// The interface the other game already speaks. Every one of these is a
	// lookup by number followed by the call the game makes today through its
	// two pointers - see Instance.cpp, where each is four lines and decides
	// nothing.
	int Run( int icarusID, char *buffer, long length ) override;
	void DeleteIcarusID( int &icarusID ) override;
	int GetIcarusID( int gameID ) override;
	int Update( int icarusID ) override;
	int IsRunning( int icarusID ) override;
	void Completed( int icarusID, int taskID ) override;
	void Precache( char *buffer, long length ) override;

	CSequencer *FindSequencer( int icarusID );

	CSequence *GetSequence( void );
	CSequence *GetSequence( int id );
	void DeleteSequence( CSequence * );

	// GetInterface stood here and returned the interface_export_t this instance
	// was created with. Nothing asks any more: the last readers wanted its
	// saved_game, and they go to IGameInterface::GetGame()->get_saved_game_file()
	// now, which is the same place Academy has always gone.

	//These are overriddable for "worst-case" save / loads
	virtual int Save( void /*FIXME*/ ) override;
	virtual int Load( void /*FIXME*/ ) override;

	void Signal( const char *identifier );
	bool CheckSignal( const char *identifier );
	void ClearSignal( const char *identifier );

protected:

	virtual int SaveSignals( void );
	virtual int SaveSequences( void );
	virtual int SaveSequenceIDTable( void );
	virtual int SaveSequencers( void );

	int AllocateSequences( int numSequences, int *idTable );

	virtual	int LoadSignals( void );
	virtual	int LoadSequencers( void );
	virtual	int LoadSequences( void );
	virtual int LoadSequence( void );

	int Free( void );

	// and m_interface with it - see the note above GetInterface.
	int					m_GUID;

	sequence_l			m_sequences;
	sequencer_l			m_sequencers;
	sequencer_m			m_sequencerMap;		//The same sequencers, by ID, so a number can find one

	signal_m			m_signals;

#ifdef _DEBUG

	int	m_DEBUG_NumSequencerAlloc;
	int	m_DEBUG_NumSequencerFreed;
	int m_DEBUG_NumSequencerResidual;

	int	m_DEBUG_NumSequenceAlloc;
	int	m_DEBUG_NumSequenceFreed;
	int m_DEBUG_NumSequenceResidual;

#endif

public:

	// Used by the new Icarus Save code.
	// PUBLIC because the buffer is written from CSequence, CSequencer and
	// CTaskManager as well, the same way Academy does it.
	enum { MAX_BUFFER_SIZE = 100000 };
	unsigned long m_ulBufferCurPos;
	unsigned long m_ulBytesRead;
	unsigned char *m_byBuffer;
	// Destroy the File Buffer.
	void DestroyBuffer();
	// Create the File Buffer.
	void CreateBuffer();
	// Write to a buffer.
	void BufferWrite( void *pSrcData, unsigned long ulNumBytesToWrite );
	// Read from a buffer.
	void BufferRead( void *pDstBuff, unsigned long ulNumBytesToRead );
};

#endif	//ICARUSIMPLEMENTATION_DEFINED
