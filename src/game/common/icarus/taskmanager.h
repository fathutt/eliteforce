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
// sequencer.h includes this file and Outcast's copy of this file included
// sequencer.h, so which of the two was entered first decided whether
// CSequencer had been declared by the time the declarations below needed it.
// Enter through taskmanager.h and sequencer.h finishes first and all is well;
// enter through sequencer.h and its include guard is already set when it
// reaches this file, so CSequencer is a name nobody has said yet. It built
// only because nothing happened to enter from that side - and the first
// attempt at sharing BlockStream changed the include order enough to do it.
//
// A pointer and a parameter need a name, not a definition. Academy has always
// done it this way, and this file is now Academy's.
class CSequencer;

#include "core/q_shared.h"

// A SHARED HEADER NAMES WHAT IT USES. These arrived here through tokenizer.h
// until that file was deleted as dead (c2843af), and through each game's own
// include order before that. Neither is a thing a file compiled twice can
// lean on.
#include <string>
#include <map>
#include <list>
#include <vector>

// For IGameInterface::GetGame()->Malloc, which is where these classes come
// from now.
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

protected:

	int		m_id;
	uint32_t	m_timeStamp;
	CBlock	*m_block;
};

// CTaskGroup

class CTaskGroup
{
public:

	typedef std::map < int, bool > taskCallback_m;

	CTaskGroup( void );
	~CTaskGroup( void );

	void Init( void );

	int Add( CTask *task );

	void SetGUID( int GUID );
	void SetParent( CTaskGroup *group )	{	m_parent = group;	}

	bool Complete(void)		const { return ( m_numCompleted == m_completedTasks.size() ); }

	bool MarkTaskComplete( int id );

	CTaskGroup *GetParent( void )	const	{	return m_parent;	}
	int	GetGUID( void )				const	{	return m_GUID;		}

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

//protected:

	taskCallback_m	m_completedTasks;

	CTaskGroup		*m_parent;

	unsigned int	m_numCompleted;
	int				m_GUID;
};

// CTaskManager
// (CSequencer is forward-declared at the top of this file, with the reason.)

class CTaskManager
{

	typedef	std::map < int, CTask * >			taskID_m;
	typedef std::map < std::string, CTaskGroup * >	taskGroupName_m;
	typedef std::map < int, CTaskGroup * >		taskGroupID_m;
	typedef std::vector < CTaskGroup * >			taskGroup_v;
	typedef std::list < CTask *>					tasks_l;

public:

	CTaskManager();
	~CTaskManager();

	int GetID();

	static CTaskManager *Create( void );

	CBlock *GetCurrentTask( void );

	int Init( CSequencer *owner );
	int	Free( void );

	int	Flush( void );

	int	SetCommand( CBlock *block, int type);
	int Completed( int id );

	int Update();
	int IsRunning( void ) const { return(!m_tasks.empty()); };
	bool IsResident( void ) const { return m_resident > 0; }

	// ITS ENTITY IS GONE. Set by DeleteIcarusID when the entity was freed while
	// this manager's Go was on the stack; from then on Go runs nothing more, and
	// CIcarus frees the manager once the last Update has returned (FND-35).
	void Orphan( void ) { m_orphaned = true; }
	bool IsOrphaned( void ) const { return m_orphaned; }

	CTaskGroup *AddTaskGroup( const char *name );
	CTaskGroup *GetTaskGroup( const char *name);
	CTaskGroup *GetTaskGroup( int id);

	int MarkTask( int id, int operation);
	CBlock *RecallTask( void );

	void Save();
	void Load();

	// Overloaded new operator.
	inline void* operator new( size_t size )
	{	// Allocate the memory.
		return IGameInterface::GetGame()->Malloc( size );
	}

	// Overloaded delete operator.
	inline void operator delete( void *pRawData )
	{	// Free the Memory.
		IGameInterface::GetGame()->Free( pRawData );
	}

protected:

	int	Go();	//Heartbeat function called once per game frame
	int CallbackCommand( CTask *task, int returnCode);

	inline bool Check( int targetID, CBlock *block, int memberNum ) const;

	int GetVector( int entID, CBlock *block, int &memberNum, vec3_t &value);
	int GetFloat( int entID, CBlock *block, int &memberNum, float &value);
	int Get( int entID, CBlock *block, int &memberNum, char **value);

	int	PushTask( CTask *task, int flag );
	CTask *PopTask( int flag );

	// Task functions
	int Rotate( CTask *task);
	int Remove( CTask *task );
	int Camera( CTask *task);
	int Print( CTask *task );
	int Sound( CTask *task);
	int Move( CTask *task );
	int Kill( CTask *task );
	int Set( CTask *task);
	int Use( CTask *task );
	int DeclareVariable( CTask *task );
	int FreeVariable( CTask *task);
	int Signal( CTask *task );
	int Play( CTask *task );

	int Wait( CTask *task, bool &completed);
	int WaitSignal( CTask *task, bool &completed);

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

	// HOW DEEP, NOT WHETHER. CSequencer::CheckAffect runs the affected
	// entity's Update from inside another Go, and that entity can be this one;
	// a bool was cleared by the inner call while the outer was still on the
	// stack, so IsResident() said "not running" to DeleteIcarusID (FND-34).
	int						m_resident;
	bool					m_orphaned;

	int						m_id;

	//CTask	*m_waitTask;		//Global pointer to the current task that is waiting for callback completion
};

#endif	//__TASK_MANAGER__
