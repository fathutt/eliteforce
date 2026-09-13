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

// Task Manager header file

#ifndef __TASK_MANAGER__
#define __TASK_MANAGER__

// NOT #include "sequencer.h", AND THAT IS THE WHOLE POINT.
//
// sequencer.h includes this file and this file included sequencer.h, so
// which of the two is entered first decided whether CSequencer was declared
// by the time the declarations below needed it. Enter through taskmanager.h
// and sequencer.h finishes first and all is well; enter through sequencer.h
// and its include guard is already set when it reaches this file, so
// CSequencer is a name nobody has said yet. It built only because nothing
// happened to enter from that side - and the first attempt at sharing
// BlockStream changed the include order enough to enter from that side.
//
// A pointer and a parameter need a name, not a definition. Academy has
// always done it this way (its taskmanager.h forward-declares and does not
// include), which is one more reason to.
class CSequencer;
#include "qcommon/q_shared.h"

// <string> and <map> came in through tokenizer.h until it was deleted as dead;
// named here because this file is the one that uses them.
#include <string>
#include <map>
#include <list>
#include <vector>

// For IGameInterface::GetGame()->Malloc, which is where these classes come
// from now. See the note on CTask below.
#include "icarus/IcarusInterface.h"

#define MAX_TASK_NAME	64
#define TASKFLAG_NORMAL	0x00000000
const int RUNAWAY_LIMIT	= 256;

enum
{
	TASK_RETURN_COMPLETE,
	TASK_RETURN_FAILED,
};

enum
{
	TASK_OK,
	TASK_FAILED,
	TASK_START,
	TASK_END,
};

// CTask

class CTask
{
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


	CTask();
	~CTask();

	static CTask *Create( int GUID, CBlock *block );

	void	Free( void );

	uint32_t GetTimeStamp( void )	const	{	return m_timeStamp;				}
	CBlock	*GetBlock( void )		const	{	return m_block;					}
	int		GetGUID( void)			const	{	return m_id;					}
	int		GetID( void )			const	{	return m_block->GetBlockID();	}

	void	SetTimeStamp( uint32_t timeStamp )	{	m_timeStamp = timeStamp;	}
	void	SetBlock( CBlock *block )			{	m_block = block;			}
	void	SetGUID( int id )					{	m_id = id;					}

protected:

	int		m_id;
	uint32_t	m_timeStamp;
	CBlock	*m_block;
};

// CTaskGroup

class CTaskGroup
{
public:

	// The zone and not the heap, for the same reason as the class above: one
	// text for two games, in the direction that adds accounting. REF-31.
	inline void *operator new( size_t size )
	{	// Allocate the memory.
		return IGameInterface::GetGame()->Malloc( size );
	}

	// Overloaded delete operator.
	inline void operator delete( void *pRawData )
	{	// Free the Memory.
		IGameInterface::GetGame()->Free( pRawData );
	}


	typedef std::map < int, bool > taskCallback_m;

	CTaskGroup( void );
	~CTaskGroup( void );

	void Init( void );

	int Add( CTask *task );

	void SetGUID( int GUID );
	void SetParent( CTaskGroup *group )	{	m_parent = group;	}

	bool Complete(void)		const { return ( m_numCompleted == (int)m_completedTasks.size() ); }

	bool MarkTaskComplete( int id );

	CTaskGroup *GetParent( void )	const	{	return m_parent;	}
	int	GetGUID( void )				const	{	return m_GUID;		}

//protected:

	taskCallback_m	m_completedTasks;

	CTaskGroup	*m_parent;

	int		m_numCompleted;
	int		m_GUID;
};

// CTaskManager

class CTaskManager
{

	typedef	std::map < int, CTask * >			taskID_m;
	typedef std::map < std::string, CTaskGroup * >	taskGroupName_m;
	typedef std::map < int, CTaskGroup * >		taskGroupID_m;
	typedef std::vector < CTaskGroup * >			taskGroup_v;
	typedef std::list < CTask *>					tasks_l;

public:

	// The zone and not the heap, for the same reason as the class above: one
	// text for two games, in the direction that adds accounting. REF-31.
	inline void *operator new( size_t size )
	{	// Allocate the memory.
		return IGameInterface::GetGame()->Malloc( size );
	}

	// Overloaded delete operator.
	inline void operator delete( void *pRawData )
	{	// Free the Memory.
		IGameInterface::GetGame()->Free( pRawData );
	}


	CTaskManager();
	~CTaskManager();

	static CTaskManager *Create( void );

	CBlock *GetCurrentTask( void );

	int Init( CSequencer *owner );
	int	Free( void );

	int	Flush( void );

	int	SetCommand( CBlock *block, int type );
	int Completed( int id );

	int Update( void );
	int IsRunning( void ) const { return(!m_tasks.empty()); };

	CTaskGroup *AddTaskGroup( const char *name );
	CTaskGroup *GetTaskGroup( const char *name );
	CTaskGroup *GetTaskGroup( int id );

	int MarkTask( int id, int operation );
	CBlock *RecallTask( void );

	void Save( void );
	void Load( void );

protected:

	int	Go( void );	//Heartbeat function called once per game frame
	int CallbackCommand( CTask *task, int returnCode );

	inline bool Check( int targetID, CBlock *block, int memberNum ) const;

	int GetVector( int entID, CBlock *block, int &memberNum, vec3_t &value );
	int GetFloat( int entID, CBlock *block, int &memberNum, float &value );
	int Get( int entID, CBlock *block, int &memberNum, char **value );

	int	PushTask( CTask *task, int flag );
	CTask *PopTask( int flag );

	// Task functions
	int Rotate( CTask *task );
	int Remove( CTask *task );
	int Camera( CTask *task );
	int Print( CTask *task );
	int Sound( CTask *task );
	int Move( CTask *task );
	int Kill( CTask *task );
	int Set( CTask *task );
	int Use( CTask *task );
	int DeclareVariable( CTask *task );
	int FreeVariable( CTask *task );
	int Signal( CTask *task );
	int Play( CTask *task );

	int Wait( CTask *task, bool &completed );
	int WaitSignal( CTask *task, bool &completed );

	int	SaveCommand( CBlock *block );

	// Variables

	CSequencer				*m_owner;
	int						m_ownerID;

	CTaskGroup				*m_curGroup;

	taskGroup_v				m_taskGroups;
	tasks_l					m_tasks;

	int						m_GUID;
	int						m_count;

	taskGroupName_m			m_taskGroupNameMap;
	taskGroupID_m			m_taskGroupIDMap;

	bool					m_resident;

	//CTask	*m_waitTask;		//Global pointer to the current task that is waiting for callback completion
};

#endif	//__TASK_MANAGER__
