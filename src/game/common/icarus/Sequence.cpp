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

// Script Command Sequences
//
//	-- jweier

// this include must remain at the top of every Icarus CPP file
#include "icarus/IcarusImplementation.h"
#include "icarus/sequence.h"

// The two iteration macros, spelled here because a shared file cannot include
// one game's icarus.h to get them. Academy already writes them out per file;
// when the last of these becomes shared they collapse into one place.
#define STL_ITERATE( a, b )		for ( a = b.begin(); a != b.end(); ++a )
#define STL_INSERT( a, b )		a.insert( a.end(), b );

#include <assert.h>
#include "core/saved_game_helper.h"
#include "icarus/IcarusInterface.h"

CSequence::CSequence( void )
{
	m_numCommands	= 0;
	m_flags			= 0;
	m_iterations	= 1;

	m_parent		= NULL;
	m_return		= NULL;
}

CSequence::~CSequence( void )
{
	Delete();
}

/*
-------------------------
Create
-------------------------
*/

CSequence *CSequence::Create( void )
{
	CSequence *seq = new CSequence;

	// No warning, and not an oversight: operator new throws on failure rather
	// than returning null, so this branch cannot be reached. Left as a guard
	// because it costs nothing; the TODO that used to ask for a message here
	// was asking for a message about something that does not happen.
	assert(seq);
	if ( seq == NULL )
		return NULL;

	seq->SetFlag( CSequence::SQ_COMMON );

	return seq;
}

/*
-------------------------
Delete
-------------------------
*/

void CSequence::Delete( void )
{
	block_l::iterator	bi;
	sequence_l::iterator si;

	//Notify the parent of the deletion
	if ( m_parent )
	{
		m_parent->RemoveChild( this );
	}

	//Clear all children
	if ( !m_children.empty() )
	{
		for ( si = m_children.begin(); si != m_children.end(); ++si )
		{
			(*si)->SetParent( NULL );
		}
	}

	//Clear all held commands
	for ( bi = m_commands.begin(); bi != m_commands.end(); ++bi )
	{
		delete (*bi);	//Free() handled internally
	}

	m_commands.clear();
	m_children.clear();
}


/*
-------------------------
AddChild
-------------------------
*/

void CSequence::AddChild( CSequence *child )
{
	assert( child );
	if ( child == NULL )
		return;

	m_children.insert( m_children.end(), child );
}

/*
-------------------------
RemoveChild
-------------------------
*/

void CSequence::RemoveChild( CSequence *child )
{
	assert( child );
	if ( child == NULL )
		return;

	//Remove the child
	m_children.remove( child );
}

/*
-------------------------
HasChild
-------------------------
*/

bool CSequence::HasChild( CSequence *sequence )
{
	sequence_l::iterator	ci;

	for ( ci = m_children.begin(); ci != m_children.end(); ++ci )
	{
		if ( (*ci) == sequence )
			return true;

		if ( (*ci)->HasChild( sequence ) )
			return true;
	}

	return false;
}

/*
-------------------------
SetParent
-------------------------
*/

void CSequence::SetParent( CSequence *parent )
{
	m_parent = parent;

	if ( parent == NULL )
		return;

	//Inherit the parent's properties (this avoids messy tree walks later on)
	if ( parent->m_flags & CSequence::SQ_RETAIN )
		m_flags |= CSequence::SQ_RETAIN;

	if ( parent->m_flags & CSequence::SQ_PENDING )
		m_flags |= CSequence::SQ_PENDING;
}

/*
-------------------------
PopCommand
-------------------------
*/

CBlock *CSequence::PopCommand( int type )
{
	CBlock	*command = NULL;

	//Make sure everything is ok
	assert( (type == CSequence::POP_FRONT) || (type == CSequence::POP_BACK) );

	if ( m_commands.empty() )
		return NULL;

	switch ( type )
	{
	case CSequence::POP_FRONT:

		command = m_commands.front();
		m_commands.pop_front();
		m_numCommands--;

		return command;
		break;

	case CSequence::POP_BACK:

		command = m_commands.back();
		m_commands.pop_back();
		m_numCommands--;

		return command;
		break;
	}

	//Invalid flag
	return NULL;
}

/*
-------------------------
PushCommand
-------------------------
*/

int CSequence::PushCommand( CBlock *block, int type )
{
	//Make sure everything is ok
	assert( (type == CSequence::PUSH_FRONT) || (type == CSequence::PUSH_BACK) );
	assert( block );

	switch ( type )
	{
	case CSequence::PUSH_FRONT:

		m_commands.push_front( block );
		m_numCommands++;

		return true;
		break;

	case CSequence::PUSH_BACK:

		m_commands.push_back( block );
		m_numCommands++;

		return true;
		break;
	}

	//Invalid flag
	return false;
}

/*
-------------------------
SetFlag
-------------------------
*/

void CSequence::SetFlag( int flag )
{
	m_flags |= flag;
}

/*
-------------------------
RemoveFlag
-------------------------
*/

void CSequence::RemoveFlag( int flag, bool children )
{
	m_flags &= ~flag;

	if ( children )
	{
		sequence_l::iterator	si;

		for ( si = m_children.begin(); si != m_children.end(); ++si )
		{
			(*si)->RemoveFlag( flag, true );
		}
	}
}

/*
-------------------------
HasFlag
-------------------------
*/

int CSequence::HasFlag( int flag )
{
	return (m_flags & flag);
}

/*
-------------------------
SetReturn
-------------------------
*/

void CSequence::SetReturn ( CSequence *sequence )
{
	assert( sequence != this );
	m_return = sequence;
}

/*
-------------------------
GetChildByIndex
-------------------------
*/

CSequence *CSequence::GetChildByIndex( int iIndex )
{
	if ( iIndex < 0 || iIndex >= (int) m_children.size() )
		return NULL;

	sequence_l::iterator iterSeq = m_children.begin();
	for ( int i = 0; i < iIndex; i++ )
	{
		++iterSeq;
	}
	return (*iterSeq);
}

/*
-------------------------
SaveCommand
-------------------------
*/

int CSequence::SaveCommand( CBlock *block )
{
	CIcarus *pIcarus = (CIcarus *)IIcarusInterface::GetIcarus();

	unsigned char	flags;
	int				numMembers, bID, size;
	CBlockMember	*bm;

	//Save out the block ID
	bID = block->GetBlockID();

	pIcarus->BufferWrite( &bID, sizeof( bID ) );

	//Save out the block's flags
	flags = block->GetFlags();

	pIcarus->BufferWrite( &flags, sizeof( flags ) );

	//Save out the number of members to read
	numMembers = block->GetNumMembers();

	pIcarus->BufferWrite( &numMembers, sizeof( numMembers ) );

	for ( int i = 0; i < numMembers; i++ )
	{
		bm = block->GetMember( i );

		//Save the block id
		bID = bm->GetID();

		pIcarus->BufferWrite( &bID, sizeof( bID ) );

		//Save out the data size
		size = bm->GetSize();

		pIcarus->BufferWrite( &size, sizeof( size ) );

		//Save out the raw data
        const uint8_t* raw_data = static_cast<const uint8_t*>(bm->GetData());

		pIcarus->BufferWrite( (void *) raw_data, size );
	}

	return true;
}

/*
-------------------------
Save
-------------------------
*/

int CSequence::Save( void )
{
	CIcarus *pIcarus = (CIcarus *)IIcarusInterface::GetIcarus();

	sequence_l::iterator	ci;
	block_l::iterator		bi;
	int						id;

	//Save the parent (by GUID)
	id = ( m_parent != NULL ) ? m_parent->GetID() : -1;

	pIcarus->BufferWrite( &id, sizeof( id ) );

	//Save the return (by GUID)
	id = ( m_return != NULL ) ? m_return->GetID() : -1;

	pIcarus->BufferWrite( &id, sizeof( id ) );

	//Save the number of children
	int iNumChildren = m_children.size();
	pIcarus->BufferWrite( &iNumChildren, sizeof( iNumChildren ) );

	//Save out the children (only by GUID)
	STL_ITERATE( ci, m_children )
	{
		id = (*ci)->GetID();

		pIcarus->BufferWrite( &id, sizeof( id ) );
	}

	//Save flags
	pIcarus->BufferWrite( &m_flags, sizeof( m_flags ) );

	//Save iterations
	pIcarus->BufferWrite( &m_iterations, sizeof( m_iterations ) );

	//Save the number of commands
	pIcarus->BufferWrite( &m_numCommands, sizeof( m_numCommands ) );

	//Save the commands
	STL_ITERATE( bi, m_commands )
	{
		SaveCommand( (*bi) );
	}

	return true;
}


/*
-------------------------
LoadCommand

One command out of the buffer and into the block the caller made.

SPLIT OUT OF Load() TO MATCH ACADEMY, which has had it as a method of its
own for twenty years while Outcast kept it inline. Nothing about what it
does changes - it is the same reads in the same order - but a shared file
cannot be two shapes, and of the two this is the one that names what the
loop body is.
-------------------------
*/

int CSequence::LoadCommand( CBlock *block )
{
	CIcarus *pIcarus = (CIcarus *)IIcarusInterface::GetIcarus();
	IGameInterface* game = IGameInterface::GetGame();

	int				bID, bSize;
	void			*bData;
	unsigned char	flags;
	int				id, numMembers;

	//Get the block ID and create a new container
	pIcarus->BufferRead( &id, sizeof( id ) );


	block->Create( id );

	//Read the block's flags
	pIcarus->BufferRead( &flags, sizeof( flags ) );

	block->SetFlags( flags );

	numMembers = 0;

	//Get the number of block members
	pIcarus->BufferRead( &numMembers, sizeof( numMembers ) );

	if ( numMembers < 0 || numMembers > 4096 )
	{
		pIcarus->BufferBreak( "a command with a member count out of range" );
		return false;
	}

	for ( int j = 0; j < numMembers; j++ )
	{
		bID = 0;

		//Get the member ID
		pIcarus->BufferRead( &bID, sizeof( bID ) );

		bSize = 0;

		//Get the member size
		pIcarus->BufferRead( &bSize, sizeof( bSize ) );

		// THE SIZE COMES FROM THE SAVE: it has to be one the type below can
		// be read from, and a string member gets a zero after it whether the
		// save wrote one or not (FND-41).
		if ( bSize > 65536 || !CIcarus::SavedMemberFits( bID, bSize ) )
		{
			pIcarus->BufferBreak( "a command member smaller than its type" );
			return false;
		}

		//Get the member's data
		if ( ( bData = game->Malloc( bSize + 1 ) ) == NULL )
			return false;

		//Get the actual raw data
		pIcarus->BufferRead( (void *) static_cast<uint8_t*>(bData), bSize );
		static_cast<char *>( bData )[bSize] = '\0';

		//Write out the correct type
		switch ( bID )
		{
		case CIcarus::TK_INT:
			{
				assert(0);
				int data = *(int *) bData;
				block->Write( CIcarus::TK_FLOAT, (float) data );
			}
			break;

		case CIcarus::TK_FLOAT:
			block->Write( CIcarus::TK_FLOAT, *(float *) bData );
			break;

		case CIcarus::TK_STRING:
		case CIcarus::TK_IDENTIFIER:
		case CIcarus::TK_CHAR:
			block->Write( CIcarus::TK_STRING, (char *) bData );
			break;

		case CIcarus::TK_VECTOR:
		case CIcarus::TK_VECTOR_START:
			block->Write( CIcarus::TK_VECTOR, *(vec3_t *) bData );
			break;

		case CIcarus::ID_TAG:
			block->Write( CIcarus::ID_TAG, (float) CIcarus::ID_TAG );
			break;

		case CIcarus::ID_GET:
			block->Write( CIcarus::ID_GET, (float) CIcarus::ID_GET );
			break;

		case CIcarus::ID_RANDOM:
			block->Write( CIcarus::ID_RANDOM, *(float *) bData );//(float) CIcarus::ID_RANDOM );
			break;

		case CIcarus::TK_EQUALS:
		case CIcarus::TK_GREATER_THAN:
		case CIcarus::TK_LESS_THAN:
		case CIcarus::TK_NOT:
			block->Write( bID, 0 );
			break;

		default:
			// An unknown member used to return here with bData still
			// allocated and the rest of the block unread - so everything
			// after it was read from the wrong place (FND-41).
			game->Free( bData );
			pIcarus->BufferBreak( "a command member of unknown type" );
			return false;
		}

		//Get rid of the temp memory
		game->Free( bData );
	}


	return true;
}

/*
-------------------------
Load
-------------------------
*/

int CSequence::Load( void )
{
	CIcarus *pIcarus = (CIcarus *)IIcarusInterface::GetIcarus();

	unsigned char	flags = 0;
	CSequence		*sequence;
	CBlock			*block;
	int				id = 0, numMembers = 0;
	int				i;

	int				bID, bSize;
	void			*bData;

	//Get the parent sequence
	pIcarus->BufferRead( &id, sizeof( id ) );

	m_parent = ( id != -1 ) ? pIcarus->GetSequence( id ) : NULL;

	//Get the return sequence
	pIcarus->BufferRead( &id, sizeof( id ) );

	m_return = ( id != -1 ) ? pIcarus->GetSequence( id ) : NULL;

	//Get the number of children
	int iNumChildren = 0;
	pIcarus->BufferRead( &iNumChildren, sizeof( iNumChildren ) );

	//Reload all children
	for ( i = 0; i < iNumChildren; i++ )
	{
		//Get the child sequence ID
		pIcarus->BufferRead( &id, sizeof( id ) );

		//Get the desired sequence
		if ( ( sequence = pIcarus->GetSequence( id ) ) == NULL )
			return false;

		//Insert this into the list
		STL_INSERT( m_children, sequence );
	}


	//Get the sequence flags
	pIcarus->BufferRead( &m_flags, sizeof( m_flags ) );

	//Get the number of iterations
	pIcarus->BufferRead( &m_iterations, sizeof( m_iterations ) );

	int	numCommands = 0;

	//Get the number of commands
	pIcarus->BufferRead( &numCommands, sizeof( numCommands ) );

	//Get all the commands
	for ( i = 0; i < numCommands; i++ )
	{
		block = new CBlock;
		if ( LoadCommand( block ) == false )
		{
			delete block;
			return false;
		}

		//Save the block
		//STL_INSERT( m_commands, block );
		PushCommand( block, CSequence::PUSH_BACK );
	}

	return true;
}
