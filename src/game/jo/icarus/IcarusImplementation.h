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

#include "icarus/blockstream.h"
#include "interface.h"
#include "icarus/taskmanager.h"
#include "icarus/sequence.h"
#include "icarus/sequencer.h"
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
// The sizes that were in interpreter.h are now members of the class, where
// Academy has always kept them - see the enum in CIcarus below. They arrived
// here as #define and that was wrong in a way only the shared file could
// show: the moment Sequencer.cpp became one text it wrote
// CIcarus::MAX_STRING_SIZE, which a macro turns into CIcarus::256. A constant
// that cannot be qualified is not the same constant.
//
// MAX_VAR_NAME went with the macros rather than into the enum: nothing in
// either tree has ever used it. vec3_t is still not brought across -
// blockstream.h already defines it.

// ICARUS_VERSION lives in src/game/common/icarus/IcarusInterface.h now, as one
// number for both games - FMT-07, decided by the owner. It stood here as a
// #define after interpreter.h was deleted as dead code.

class CIcarus : public IIcarusInterface
{
public:


	// THE TOKEN VOCABULARY, MOVED IN FROM tokenizer.h - ARC-07, second half.
	//
	// Same reason as the block below it and found the same way: the shared
	// Sequence.cpp names TK_INT and TK_STRING, Academy has them inside the
	// class (IcarusImplementation.h:153) and Outcast had them global next
	// door, so the one file could not name them at all.
	//
	// It goes ABOVE the interpreter block because that block starts at
	// TK_USERDEF and would not find it otherwise.
	enum
	{
		TK_EOF = -1,
		TK_UNDEFINED,
		TK_COMMENT,
		TK_EOL,
		TK_CHAR,
		TK_STRING,
		TK_INT,
		TK_INTEGER = TK_INT,
		TK_FLOAT,
		TK_IDENTIFIER,
		TK_USERDEF,
	};
	// THE SCRIPT VOCABULARY, MOVED IN FROM interpreter.h - ARC-07.
	//
	// Academy has always kept these inside the class; Outcast had them as four
	// global enums next door. The difference is not cosmetic: a file shared by
	// both games cannot name one of these constants at all while the two
	// disagree about the scope, which is what stopped the first attempt at
	// ARC-25 dead on BlockStream.
	//
	// The values are unchanged. TK_BLOCK_START still starts at TK_USERDEF, the
	// ID block still continues from NUM_USER_TOKENS and the type block from
	// NUM_IDS, so a compiled .ibi written before this commit reads back the
	// same afterwards.

	//Token defines
	enum
	{
		TK_BLOCK_START = TK_USERDEF,
		TK_BLOCK_END,
		TK_VECTOR_START,
		TK_VECTOR_END,
		TK_OPEN_PARENTHESIS,
		TK_CLOSED_PARENTHESIS,
		TK_VECTOR,
		TK_GREATER_THAN,
		TK_LESS_THAN,
		TK_EQUALS,
		TK_NOT,

		NUM_USER_TOKENS
	};

	//ID defines
	enum
	{
		ID_AFFECT = NUM_USER_TOKENS,
		ID_SOUND,
		ID_MOVE,
		ID_ROTATE,
		ID_WAIT,
		ID_BLOCK_START,
		ID_BLOCK_END,
		ID_SET,
		ID_LOOP,
		ID_LOOPEND,
		ID_PRINT,
		ID_USE,
		ID_FLUSH,
		ID_RUN,
		ID_KILL,
		ID_REMOVE,
		ID_CAMERA,
		ID_GET,
		ID_RANDOM,
		ID_IF,
		ID_ELSE,
		ID_REM,
		ID_TASK,
		ID_DO,
		ID_DECLARE,
		ID_FREE,
		ID_DOWAIT,
		ID_SIGNAL,
		ID_WAITSIGNAL,
		ID_PLAY,

		ID_TAG,
		ID_EOF,
		NUM_IDS
	};

	//Type defines
	enum
	{
		//Wait types
		TYPE_WAIT_COMPLETE	 = NUM_IDS,
		TYPE_WAIT_TRIGGERED,

		//Set types
		TYPE_ANGLES,
		TYPE_ORIGIN,

		//Affect types
		TYPE_INSERT,
		TYPE_FLUSH,

		//Camera types
		TYPE_PAN,
		TYPE_ZOOM,
		TYPE_MOVE,
		TYPE_FADE,
		TYPE_PATH,
		TYPE_ENABLE,
		TYPE_DISABLE,
		TYPE_SHAKE,
		TYPE_ROLL,
		TYPE_TRACK,
		TYPE_DISTANCE,
		TYPE_FOLLOW,

		//Variable type
		TYPE_VARIABLE,

		TYPE_EOF,
		NUM_TYPES
	};

	enum
	{
		MSG_COMPLETED,
		MSG_EOF,
		NUM_MESSAGES,
	};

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

	// SEQUENCERS WHOSE ENTITY WAS FREED WHILE THEIR SCRIPT WAS RUNNING. Out of
	// m_sequencers and the map already - nothing finds, updates or saves them -
	// and freed by ReapDoomed once their task manager is no longer on the
	// stack (FND-35).
	sequencer_l				m_doomed;
	void ReapDoomed( bool force );
	void DestroySequencer( CSequencer *sequencer );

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
	enum
	{
		MAX_BUFFER_SIZE			= 100000,
		MAX_STRING_SIZE			= 256,
	};
	unsigned long m_ulBufferCurPos;
	unsigned long m_ulBytesRead;
	unsigned char *m_byBuffer;
	// How much of m_byBuffer holds data while loading - the size of the ISEQ
	// chunk that was read, not MAX_BUFFER_SIZE - and whether a read or a write
	// has fallen off the buffer. Load and Save return false once it is set (FND-42).
	unsigned long m_ulBufferSize;
	bool m_bBufferBroken;
	// Destroy the File Buffer.
	void DestroyBuffer();
	// Create the File Buffer.
	void CreateBuffer();
	// Write to a buffer.
	void BufferWrite( void *pSrcData, unsigned long ulNumBytesToWrite );
	// Read from a buffer.
	void BufferRead( void *pDstBuff, unsigned long ulNumBytesToRead );
	// A length-prefixed string from the buffer into dst: the length must be
	// 1..dstSize and the string must end in its zero, or the load is broken (FND-40).
	bool BufferReadString( char *dst, int dstSize );
	// Marks the load broken and says why. Every Load* that finds the save
	// does not add up calls it; CIcarus::Load then returns false (FND-41).
	void BufferBreak( const char *why );
	// Whether a saved block member of this type holds enough bytes to be read
	// as that type - what the loaders dereference must be there (FND-41).
	static bool SavedMemberFits( int id, int size );
};

#endif	//ICARUSIMPLEMENTATION_DEFINED
