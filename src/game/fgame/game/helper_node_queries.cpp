// GAME-11: Decomposed from helper_node.cpp
#include "_pch_cpp.h"
#include "helper_node.h"
#include "actor.h"

extern Container<HelperNode*> HelperNodes;
extern char CoverTypeStrings[ COVER_TYPE_TOTAL_NUMBER ][ 32 ];
extern char CoverDirStrings[ COVER_DIRECTION_TOTAL_NUMBER ][ 32 ];
extern char DescriptorTypeStrings[ DESCRIPTOR_TOTAL_NUMBER ][ 32 ];

int HelperNode::GetID()
{
	return _id;
}

//
// Name:        GetAnimCount()
// Class:       HelperNode
//
// Description: Returns the _animcount variable
//
// Parameters:  None
//
// Returns:     _animcount
//
int HelperNode::GetAnimCount()
{
	return _animcount;
}

//
// Name:        GetMaxKills()
// Class:       HelperNode
//
// Description: Returns the _maxkills variable
//
// Parameters:  None
//
// Returns:     _maxkills
//
int HelperNode::GetMaxKills()
{
	return _maxkills;
}

//
// Name:        GetWaitTime()
// Class:       HelperNode
//
// Description: Returns _waittime
//
// Parameters:  None
//
// Returns:     _waittime
//
float HelperNode::GetWaitTime()
{
	return _waittime;
}


//
// Name:        GetMinHealth()
// Class:       HelperNode
//
// Description: Returns _minhealth variable
//
// Parameters:  None
//
// Returns:     _minhealth
//
float HelperNode::GetMinHealth()
{
	return _minhealth;
}


//
// Name:        GetMinEnemyRange()
// Class:       HelperNode
//
// Description: Returns _minenemyrange;
//
// Parameters:  None
//
// Returns:     _minenemyrange
//
float HelperNode::GetMinEnemyRange()
{
	return _minenemyrange;
}

float HelperNode::GetActivationRange()
{
	return _activationRange;
}

//
// Name:        GetCoverType()
// Class:       HelperNode
//
// Description: Returns _covertype
//
// Parameters:  None
//
// Returns:     _covertype
//
CoverType_t HelperNode::GetCoverType()
{  
	return _covertype;
}


//
// Name:        GetCoverDirection()
// Class:       HelperNode
//
// Description: Returns _coverdir
//
// Parameters:  None
//
// Returns:     _coverdir
//
CoverDirection_t HelperNode::GetCoverDirection()
{
	return _coverdir;
}


//
// Name:        GetDescriptor
// Class:       HelperNode
//
// Description: Returns _descriptor
//
// Parameters:  None
//
// Returns:     NodeDescriptorType_t
//
NodeDescriptorType_t HelperNode::GetDescriptor()
{
	return _descriptor;
}

float HelperNode::GetPriority()
{
	return _priority;
}

//======================================
// Helper Node Queries
//======================================


//
// Name:        isOfType()
// Class:       HelperNode
//
// Description: Checks if the nodeflags match the passed in mask
//
// Parameters:  unsigned int mask
//
// Returns:     true or false;
//
qboolean HelperNode::isOfType(unsigned int mask)
{
	return _nodeflags & ( mask );
}


//
// Name:        isAnimActive()
// Class:       HelperNode
//
// Description: Returns _animactive
//
// Parameters:  None
//
// Returns:     true or false
//
qboolean HelperNode::isAnimActive()
{
	return _animactive;
}


//
// Name:        isCoverActive()
// Class:       HelperNode
//
// Description: Returns _coveractive
//
// Parameters:  None
//
// Returns:     true or false
//
qboolean HelperNode::isCoverActive()
{
	return _coveractive;
}


//
// Name:        isWaitRandom()
// Class:       HelperNode
//
// Description: Returns _waitrandom
//
// Parameters:  None
//
// Returns:     true or false
//
qboolean HelperNode::isWaitRandom()
{
	return _waitrandom;
}


//
// Name:        isWaitForAnim()
// Class:       HelperNode
//
// Description: Returns _waitforanim
//
// Parameters:  None
//
// Returns:     true or false
//
qboolean HelperNode::isWaitForAnim()
{
	return _waitforanim;
}


//
// Name:        isChanged()
// Class:       HelperNode
//
// Description: Returns _criticalchange
//
// Parameters:  None
//
// Returns:     true or false
//
qboolean HelperNode::isChanged()
{
	return _criticalchange;
}

qboolean HelperNode::isReserved()
{
	return _reserved;
}

//======================================
// Helper Node Utility
//======================================


//
// Name:        RunEntryThread()
// Class:       HelperNode
//
// Description: Runs the entry thread
//
// Parameters:  None
//
// Returns:     None
//
void HelperNode::RunEntryThread()
{
	if ( _entryThread.length() <= 0 )
		return;
	
	CThread *thread;
	
	thread = Director.CreateThread( _entryThread );
	
	if ( thread )
		thread->DelayedStart( 0.0f );
}


//
// Name:        RunExitThread()
// Class:       HelperNode
//
// Description: Runs the exit thread
//
// Parameters:  None
//
// Returns:     None
//
void HelperNode::RunExitThread()
{
	if ( _exitThread.length() <= 0 )
		return;
	
	CThread *thread;
	
	thread = Director.CreateThread( _exitThread );
	
	if ( thread )
		thread->DelayedStart( 0.0f );
}


//======================================
// Helper Node Convience Functions
//======================================

//
// Name:        _CoverTypeForString()
// Class:        HelperNode
//
// Description:  Returns the enumerated covertype based on the string
//
// Parameters:   const str &covertype
//
// Returns:      CoverType_t coverType
//
CoverType_t HelperNode::_CoverTypeForString( const str &covertype )
{
	CoverType_t coverType;
	
	for ( int i = 0 ; i < COVER_TYPE_TOTAL_NUMBER ; i++ )
	{
		if ( !Q_stricmp(covertype.c_str() , CoverTypeStrings[i] ) )
		{
			coverType = (CoverType_t)i;
			return coverType;
		}
		
	}
	
	gi.WDPrintf( "Unknown CoverType - %s\n", covertype.c_str() );
	return COVER_TYPE_NONE;
}


//
// Name:        _CoverDirectionForString()
// Class:        HelperNode
//
// Description:  Returns the enumerated coverdir based on the string
//
// Parameters:   const str &coverdir
//
// Returns:      CoverType_t coverDir
//
CoverDirection_t HelperNode::_CoverDirectionForString( const str &coverdir )
{
	CoverDirection_t coverDir;
	
	for ( int i = 0 ; i < COVER_DIRECTION_TOTAL_NUMBER ; i++ )
	{
		if ( !Q_stricmp(coverdir.c_str() , CoverDirStrings[i] ) )
		{
			coverDir = (CoverDirection_t)i;
			return coverDir;
		}
		
	}
	
	gi.WDPrintf( "Unknown CoverDirection - %s\n", coverdir.c_str() );
	return COVER_DIRECTION_NONE;
}


//
// Name:        _CoverDirectionForString()
// Class:        HelperNode
//
// Description:  Returns the enumerated coverdir based on the string
//
// Parameters:   const str &coverdir
//
// Returns:      CoverType_t coverDir
//
NodeDescriptorType_t HelperNode::_DescriptorForString( const str &descriptor )
{
	NodeDescriptorType_t descriptorType;
	
	for ( int i = 0 ; i < DESCRIPTOR_TOTAL_NUMBER ; i++ )
	{
		if ( !Q_stricmp(descriptor.c_str() , DescriptorTypeStrings[i] ) )
		{
			descriptorType = (NodeDescriptorType_t)i;
			return descriptorType;
		}
		
	}
	
	gi.WDPrintf( "Unknown Descriptor - %s\n", descriptor.c_str() );
	return DESCRIPTOR_NONE;
}

//
// Name:        FindClosestHelperNode()
// Class:       None
//
// Description: Return nearest valid helpernode based on the criteria passed in
//
// Parameters:  Actor &self -- Actor looking for the node
//              int mask    -- Mask of the node
//
// Returns:     HelperNode* bestNode
//
namespace
{
bool TryComputeHelperPathLength( const Actor &self, FindMovementPath &find, const Vector &from, const Vector &to, float &outLen )
{
	if ( !self.GetActorFlag( ACTOR_FLAG_STRICTLY_FOLLOW_PATHS ) && gi.Nav_FindPath )
	{
		vec3_t navPts[ 64 ];
		const int navCount = gi.Nav_FindPath( from, to, navPts, 64 );
		if ( navCount >= 2 )
		{
			float total = 0.0f;
			for ( int k = 1; k < navCount; ++k )
			{
				const float dx = navPts[ k ][ 0 ] - navPts[ k - 1 ][ 0 ];
				const float dy = navPts[ k ][ 1 ] - navPts[ k - 1 ][ 1 ];
				const float dz = navPts[ k ][ 2 ] - navPts[ k - 1 ][ 2 ];
				total += sqrtf( dx * dx + dy * dy + dz * dz );
			}
			outLen = total;
			return true;
		}
	}
	Path *path = find.FindPath( from, to );
	if ( !path )
		return false;
	outLen = path->Length();
	delete path;
	return true;
}
} // namespace

HelperNode* HelperNode::FindClosestHelperNode( Actor &self , int mask , float maxDist , float minDistanceFromPlayer, bool unreserveCurrentNode )
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            pathLen;
	float            bestDist;
	float            activationRange;
	FindMovementPath find;
	int              nodeID;
	
	
	// Set up our pathing heuristics
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;
	
	// Initialize our nodes and distances
	bestNode   = NULL;
	bestDist   = 999999999.8f;
	pathLen    = bestDist - 1.0f;
	
	//We are going to loop through all the helper nodes in the level, find ones matching
	//our mask, and compare path lengths to each of them.  We can't do a plain ol'line of
	//sight check, because, it seems valid to me that the nearest helpernode might not be
	//visible.  We also can't just compare raw proximity, because we could have a node that
	//is technically "closer" but behind a wall, forcing us to path a very long way to get
	//to it.
	
	//Note this is a potientially VERY expensive function, and we need to keep an eye on it
	//to make sure its not called a lot, and keep in mind that it may be a candidate for
	//extensive optmization   
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node && node->isOfType(mask))
		{
			activationRange = node->GetActivationRange();
			
			
			if ( activationRange > 0 )
			{
				if ( !self.WithinDistance( node->origin, activationRange ) )
					continue;
			}
			else
			{
				if ( !self.WithinDistance( node->origin, maxDist ) )
					continue;
			}
			
			if ( node == self.ignoreHelperNode.node )
				continue;
			
			if ( node->isReserved() )
				continue;
			
			Player* player;
			player = GetPlayer(0);
			if ( !player ) return NULL;

			if ( player->WithinDistance( node->origin , minDistanceFromPlayer ) )
				continue;

			if ( TryComputeHelperPathLength( self, find, self.origin, node->origin, pathLen ) && pathLen < bestDist )
            {  
				bestDist = pathLen;
				bestNode = node;
            }
			
		}
		
		
	}
	
    if ( self.currentHelperNode.node && unreserveCurrentNode )
		self.currentHelperNode.node->UnreserveNode();
	
	self.currentHelperNode.node = bestNode;
	self.currentHelperNode.mask = mask;
	
	if ( bestNode )
		bestNode->ReserveNode();
	
	return bestNode;
}


//
// Name:        FindClosestHelperNode()
// Class:       None
//
// Description: Return nearest valid helpernode based on the criteria passed in
//
// Parameters:  Actor &self -- Actor looking for the node
//              int mask    -- Mask of the node
//
// Returns:     HelperNode* bestNode
//
HelperNode* HelperNode::FindClosestHelperNode( Actor &self , int mask , NodeDescriptorType_t descriptor, float maxDist)
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            pathLen;
	float            bestDist;
	float            activationRange;
	FindMovementPath find;
	int              nodeID;
	
	
	// Set up our pathing heuristics
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;
	
	// Initialize our nodes and distances
	bestNode   = NULL;
	bestDist   = 999999999.8f;
	pathLen    = bestDist - 1.0f;
	
	//We are going to loop through all the helper nodes in the level, find ones matching
	//our mask, and compare path lengths to each of them.  We can't do a plain ol'line of
	//sight check, because, it seems valid to me that the nearest helpernode might not be
	//visible.  We also can't just compare raw proximity, because we could have a node that
	//is technically "closer" but behind a wall, forcing us to path a very long way to get
	//to it.
	
	//Note this is a potientially VERY expensive function, and we need to keep an eye on it
	//to make sure its not called a lot, and keep in mind that it may be a candidate for
	//extensive optmization   
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node && node->isOfType(mask) && node->GetDescriptor() == descriptor )
		{
			activationRange = node->GetActivationRange();
			
			if ( node->isReserved() )
				continue;
			
			if ( node == self.ignoreHelperNode.node )
				continue;
			
			
			if ( activationRange > 0 )
			{
				if ( !self.WithinDistance( node->origin, activationRange ) )
					continue;
			}
			else
			{
				if ( !self.WithinDistance( node->origin, maxDist ) )
					continue;
			}
			
			if ( TryComputeHelperPathLength( self, find, self.origin, node->origin, pathLen ) && pathLen < bestDist )
            {  
				bestDist = pathLen;
				bestNode = node;
            }
			
		}
		
		
	}
	
	if ( self.currentHelperNode.node )
		self.currentHelperNode.node->UnreserveNode();
	
	self.currentHelperNode.node = bestNode;
	self.currentHelperNode.mask = mask;
	
	if ( bestNode )
		bestNode->ReserveNode();
	
	return bestNode;
}

HelperNode* HelperNode::FindClosestHelperNodeAtDistanceFrom( Actor &self , Entity *ent , int mask , NodeDescriptorType_t descriptor , float maxDistFromSelf , float minDistFromEnt )
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            pathLen;
	float            bestDist;
	float            activationRange;
	FindMovementPath find;
	int              nodeID;
	
	
	// Set up our pathing heuristics
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;
	
	// Initialize our nodes and distances
	bestNode   = NULL;
	bestDist   = 999999999.8f;
	pathLen    = bestDist - 1.0f;
	
	//We are going to loop through all the helper nodes in the level, find ones matching
	//our mask, and compare path lengths to each of them.  We can't do a plain ol'line of
	//sight check, because, it seems valid to me that the nearest helpernode might not be
	//visible.  We also can't just compare raw proximity, because we could have a node that
	//is technically "closer" but behind a wall, forcing us to path a very long way to get
	//to it.
	
	//Note this is a potientially VERY expensive function, and we need to keep an eye on it
	//to make sure its not called a lot, and keep in mind that it may be a candidate for
	//extensive optmization   
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node && node->isOfType(mask) && node->GetDescriptor() == descriptor )
		{
			activationRange = node->GetActivationRange();
			
			if ( node->isReserved() )
				continue;
			
			if ( activationRange > 0 )
			{
				if ( !self.WithinDistance( node->origin, activationRange ) )
					continue;
			}
			else
			{
				if ( !self.WithinDistance( node->origin, maxDistFromSelf ) )
					continue;
			}
			
			if ( ent->WithinDistance( node->origin , minDistFromEnt ) )
				continue;
			
			if ( TryComputeHelperPathLength( self, find, self.origin, node->origin, pathLen ) && pathLen < bestDist )
			{  
				bestDist = pathLen;
				bestNode = node;
			}
		}
	}
	
	self.currentHelperNode.node = bestNode;
	self.currentHelperNode.mask = mask;
	return bestNode;
}

HelperNode* HelperNode::FindHelperNodeClosestToWithoutPathing( Actor &self , Entity *ent , int mask , float maxDist )
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            pathLen;
	float            bestDist;
	float            activationRange;
	int              nodeID;
	
	
	if ( !ent )
		return NULL;
	
	// Initialize our nodes and distances
	bestNode   = NULL;
	bestDist   = 999999999.8f;
	pathLen    = bestDist - 1.0f;
	
	//We are going to loop through all the helper nodes in the level, find ones matching
	//our mask, and compare path lengths to each of them.  We can't do a plain ol'line of
	//sight check, because, it seems valid to me that the nearest helpernode might not be
	//visible.  We also can't just compare raw proximity, because we could have a node that
	//is technically "closer" but behind a wall, forcing us to path a very long way to get
	//to it.
	
	//Note this is a potientially VERY expensive function, and we need to keep an eye on it
	//to make sure its not called a lot, and keep in mind that it may be a candidate for
	//extensive optmization   
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node && node->isOfType(mask))
		{
			activationRange = node->GetActivationRange();
			
			if ( activationRange > 0 )
			{
				if ( !ent->WithinDistance( node->origin, activationRange ) )
					continue;
			}
			else
			{
				if ( !ent->WithinDistance( node->origin, maxDist ) )
					continue;
			}
			
			if ( node == self.ignoreHelperNode.node )
				continue;
			
			if ( node->isReserved() )
				continue;
			
			Vector pathToNode = ent->origin - node->origin;
			pathLen = pathToNode.length();
			
			if ( pathLen < bestDist )
            {  
				bestDist = pathLen;
				bestNode = node;
            }
			
		}
		
		
	}
	
	if ( self.currentHelperNode.node )
		self.currentHelperNode.node->UnreserveNode();
	
	self.currentHelperNode.node = bestNode;
	self.currentHelperNode.mask = mask;
	
	if ( bestNode )
		bestNode->ReserveNode();
	
	return bestNode;
}



HelperNode* HelperNode::FindHelperNodeClosestTo( Actor &self, Entity *ent , int mask , float maxDist )
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            pathLen;
	float            bestDist;
	float            activationRange;
	FindMovementPath find;
	int              nodeID;
	
	
	if ( !ent )
		return NULL;
	
	// Set up our pathing heuristics
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;
	
	// Initialize our nodes and distances
	bestNode   = NULL;
	bestDist   = 999999999.8f;
	pathLen    = bestDist - 1.0f;
	
	//We are going to loop through all the helper nodes in the level, find ones matching
	//our mask, and compare path lengths to each of them.  We can't do a plain ol'line of
	//sight check, because, it seems valid to me that the nearest helpernode might not be
	//visible.  We also can't just compare raw proximity, because we could have a node that
	//is technically "closer" but behind a wall, forcing us to path a very long way to get
	//to it.
	
	//Note this is a potientially VERY expensive function, and we need to keep an eye on it
	//to make sure its not called a lot, and keep in mind that it may be a candidate for
	//extensive optmization   
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node && node->isOfType(mask))
		{
			activationRange = node->GetActivationRange();
			
			if ( activationRange > 0 )
			{
				if ( !ent->WithinDistance( node->origin, activationRange ) )
					continue;
			}
			else
			{
				if ( !ent->WithinDistance( node->origin, maxDist ) )
					continue;
			}
			
			if ( node == self.ignoreHelperNode.node )
				continue;
			
			if ( node->isReserved() )
				continue;
			
			if ( TryComputeHelperPathLength( self, find, ent->origin, node->origin, pathLen ) && pathLen < bestDist )
            {  
				bestDist = pathLen;
				bestNode = node;
            }
			
		}
		
		
	}
	
	if ( self.currentHelperNode.node )
		self.currentHelperNode.node->UnreserveNode();
	
	self.currentHelperNode.node = bestNode;
	self.currentHelperNode.mask = mask;
	
	if ( bestNode )
		bestNode->ReserveNode();
	
	return bestNode;
}

//
// Name:        FindClosestHelperNodeWithoutPathing()
// Class:       None
//
// Description: Return nearest valid helpernode based on the criteria passed in
//
// Parameters:  Actor &self -- Actor looking for the node
//              int mask    -- Mask of the node
//
// Returns:     HelperNode* bestNode
//
HelperNode* HelperNode::FindClosestHelperNodeWithoutPathing( Actor &self, float maxDist)
{
	// Set up our pathing heuristics
	FindMovementPath find;
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;
	
	// Initialize our nodes and distances
	HelperNode *bestNode = NULL;
	float bestDistance = 999999999.8f;
	
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		HelperNode *node = NULL;
		node = HelperNodes.ObjectAt( i );
		int nodeID = node->GetID();
		
		if ( ( nodeID != -1 ) && ( nodeID != self.currentHelperNode.nodeID) )
			continue;
		
		float activationRange = node->GetActivationRange();
		
		if ( activationRange > 0 )
		{
			if ( !self.WithinDistance( node->origin, activationRange ) )
				continue;
		}
		else
		{
			if ( !self.WithinDistance( node->origin, maxDist ) )
				continue;
		}
		
		float currentDistance = Vector::Distance( self.origin, node->origin );
		
		if ( currentDistance < bestDistance )
        {  
			bestDistance = currentDistance;
			bestNode = node;
		}
	}
	
	self.currentHelperNode.node = bestNode;
	return bestNode;
}

HelperNode* HelperNode::FindClosestHelperNodeThatCannotSeeEntity( Actor &self , int mask , unsigned int , float maxDist , float minDist , Entity *ent , float minDistFromPlayer )
{
	HelperNode			*node;
	HelperNode			*bestNode;      
	float				pathLen;
	float				bestDist;
	float				activationRange;
	FindMovementPath	find;
	int					nodeID;
	trace_t				trace;
	
	
	// Set up our pathing heuristics
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;
	
	// Initialize our nodes and distances
	bestNode	= NULL;
	bestDist	= 999999999.8f;
	pathLen	= bestDist - 1.0f;
	
	//We are going to loop through all the helper nodes in the level, find ones matching
	//our mask, and compare path lengths to each of them.  We can't do a plain ol'line of
	//sight check, because, it seems valid to me that the nearest helpernode might not be
	//visible.  We also can't just compare raw proximity, because we could have a node that
	//is technically "closer" but behind a wall, forcing us to path a very long way to get
	//to it.
	
	//Note this is a potientially VERY expensive function, and we need to keep an eye on it
	//to make sure its not called a lot, and keep in mind that it may be a candidate for
	//extensive optmization   
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;

		
		if ( node && node->isOfType(mask))
		{
			
			activationRange = node->GetActivationRange();
			
			if ( activationRange > 0 )
			{
				if ( !self.WithinDistance( node->origin, activationRange ) )
					continue;
			}
			else
			{
				if ( !self.WithinDistance( node->origin, maxDist ) )
					continue;
			}
			
			if ( node->isReserved() )
				continue;

			//Check if node is within the minimum distance of the player
			Player* player;
			player = GetPlayer(0);
			if ( !player ) return NULL;

			if ( player->WithinDistance( node->origin , minDistFromPlayer ) )
				continue;

			
			if ( !TryComputeHelperPathLength( self, find, self.origin, node->origin, pathLen ) )
				continue;
			
			if ( pathLen < bestDist && !ent->WithinDistance( node->origin , minDist ) )
			{  
				Vector endPos;
				endPos = ent->centroid;

				if ( ent->isSubclassOf(Actor) )
					{
					Actor *theActor;
					theActor = (Actor*)ent;
					endPos = theActor->EyePosition();
					}

				trace = G_Trace( node->origin , vec_zero , vec_zero , endPos , NULL , MASK_OPAQUE, false, "FindClosestHelperNode");
				if ( trace.fraction > .9 )
					continue;
				
				bestDist = pathLen;
				bestNode = node;			
			}  
		}
	}
	
	
	if ( bestNode && self.currentHelperNode.node )
		self.currentHelperNode.node->UnreserveNode();
	
	if ( bestNode )
	{
		self.currentHelperNode.node = bestNode;
		self.currentHelperNode.mask = mask;
	}
	
	if ( bestNode )
		bestNode->ReserveNode();
	
	return bestNode;
}


HelperNode* HelperNode::FindClosestHelperNode( Actor &self , const str& customType , float maxDist)
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            pathLen;
	float            bestDist;
	FindMovementPath find;
	int              nodeID;
	
	
	// Set up our pathing heuristics
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;
	
	// Initialize our nodes and distances
	bestNode   = NULL;
	bestDist   = 999999999.8f;
	pathLen    = bestDist - 1.0f;
	
	//We are going to loop through all the helper nodes in the level, find ones matching
	//our mask, and compare path lengths to each of them.  We can't do a plain ol'line of
	//sight check, because, it seems valid to me that the nearest helpernode might not be
	//visible.  We also can't just compare raw proximity, because we could have a node that
	//is technically "closer" but behind a wall, forcing us to path a very long way to get
	//to it.
	
	//Note this is a potientially VERY expensive function, and we need to keep an eye on it
	//to make sure its not called a lot, and keep in mind that it may be a candidate for
	//extensive optmization
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node == self.ignoreHelperNode.node )
			continue;
		
		if ( node->isReserved() )
			continue;
		
		if ( node && node->isOfType(NODETYPE_CUSTOM))
		{
			str type;
			type = node->GetCustomType();
			
			if ( !Q_stricmp(type.c_str() , customType.c_str() ) )
            {
				if ( !self.WithinDistance( node->origin , maxDist ) )
					continue;
				
				if ( TryComputeHelperPathLength( self, find, self.origin, node->origin, pathLen ) && pathLen < bestDist )
				{  
					bestDist = pathLen;
					bestNode = node;
				}
            }
			
		}
		
		
	}
	
	
	if ( self.currentHelperNode.node )
		self.currentHelperNode.node->UnreserveNode();
	
	self.currentHelperNode.node = bestNode;
	self.currentHelperNode.mask = NODETYPE_CUSTOM;
	
	if ( bestNode )
		bestNode->ReserveNode();
	
	
	return bestNode;
}






HelperNode* HelperNode::FindHighestPriorityNode(  Actor& self , const str& customType  )
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            priority;
	float            bestPriority;
	int              nodeID;
	
	
	// Initialize our nodes and priorities
	bestNode     = NULL;
	priority     = 0.0f;
	bestPriority = 0.0f;
	
	
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node->isReserved() )
			continue;
		
		if ( node->isOfType(NODETYPE_CUSTOM))
		{
			str type;
			type = node->GetCustomType();
			
			if ( !stricmp(type.c_str() , customType.c_str() ) )
			{
				priority = node->GetPriority();
				if ( priority > bestPriority )
				{
					bestPriority = priority;
					bestNode = node;
				}
			}
			
		}
		
		
	}
	
	self.currentHelperNode.node = bestNode;
	self.currentHelperNode.mask = NODETYPE_CUSTOM;
	return bestNode;
}

HelperNode* HelperNode::FindHighestPriorityNode(  Actor& self , const str& customType , const str &targetedTo  )
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            priority;
	float            bestPriority;
	int              nodeID;
	
	
	// Initialize our nodes and priorities
	bestNode     = NULL;
	priority     = 0.0f;
	bestPriority = 999999.0f;
	
	
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node->isReserved() )
			continue;
		
		if ( node->isOfType(NODETYPE_CUSTOM))
		{
			str type;
			type = node->GetCustomType();
			
			if ( !stricmp(type.c_str() , customType.c_str() ) && !stricmp(node->target, targetedTo.c_str() ) )
			{
				priority = node->GetPriority();
				if ( priority < bestPriority )
				{
					bestPriority = priority;
					bestNode = node;
				}
			}
			
		}
		
		
	}
	
	self.currentHelperNode.node = bestNode;
	self.currentHelperNode.mask = NODETYPE_CUSTOM;
	return bestNode;
}

//
// Name:        FindClosestHelperNode()
// Class:       None
//
// Description: Return nearest valid helpernode based on the criteria passed in
//
// Parameters:  Actor &self -- Actor looking for the node
//              int mask    -- Mask of the node
//
// Returns:     HelperNode* bestNode
//
HelperNode* HelperNode::FindClosestHelperNode( Actor &self , const str& targetName )
{
	HelperNode      *node;
	HelperNode      *bestNode;      
	float            pathLen;
	float            bestDist;   
	FindMovementPath find;
	
	// Set up our pathing heuristics
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;
	
	// Initialize our nodes and distances
	bestNode   = NULL;
	bestDist   = 999999999.8f;
	pathLen    = bestDist - 1.0f;
	
	//We are going to loop through all the helper nodes in the level, find ones matching
	//our mask, and compare path lengths to each of them.  We can't do a plain ol'line of
	//sight check, because, it seems valid to me that the nearest helpernode might not be
	//visible.  We also can't just compare raw proximity, because we could have a node that
	//is technically "closer" but behind a wall, forcing us to path a very long way to get
	//to it.
	
	//Note this is a potientially VERY expensive function, and we need to keep an eye on it
	//to make sure its not called a lot, and keep in mind that it may be a candidate for
	//extensive optmization   
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		
		
		
		if ( node && node->targetname == targetName )
		{
			if ( TryComputeHelperPathLength( self, find, self.origin, node->origin, pathLen ) && pathLen < bestDist )
            {  
				bestDist = pathLen;
				bestNode = node;
            }
			
		}
		
		
	}
	
	self.currentHelperNode.node = bestNode;
	return bestNode;
}

//--------------------------------------------------------------
// Name:		isHelperNodeInRange()
// Class:		HelperNode
//
// Description:	Checks if the helper node is within range
//
// Parameters:	Actor &self,
//				int mask,
//				float range,
//
// Returns:		true or false;
//--------------------------------------------------------------
bool HelperNode::isHelperNodeInRange( Actor &self , int mask , float range )
{
	HelperNode      *node;
	
	node = FindHelperNodeClosestTo( self, &self, mask , range );
	if ( node )
		return true;
	
	return false;
	
}

//
// Name:        GetTargetdHelperNode()
// Class:       None
//
// Description: Returns the helpernode with the passed in targetName
//
// Parameters: const str &targetName -- the targetName of the node to find
//
// Returns:    HelperNode* node
//
HelperNode* HelperNode::GetTargetedHelperNode( const str& targetName )
{
	HelperNode      *node;   
	
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		
		if ( node && (!Q_stricmp( node->targetname , targetName.c_str() ) ) )
		{
			return node;
		}
	}
	
	return NULL;
}

//
// Name:        GetHelperNodeMask()
// Class:       None
//
// Description: Returns an integer bit mask based on the string passed in
//
// Parameters:  const str& type -- string of the node type
//
// Returns:     int mask
//
int HelperNode::GetHelperNodeMask( const str& type )
{
	int mask;
	
	mask = 0;
	// Create our mask
	if ( !Q_stricmp( type.c_str() , "flee" ) )
		mask |= NODETYPE_FLEE;
	else if ( !Q_stricmp( type.c_str() , "work" ) )
		mask |= NODETYPE_WORK;
	else if ( !Q_stricmp( type.c_str() , "anim" ) )
		mask |= NODETYPE_ANIM;
	else if ( !Q_stricmp( type.c_str() , "cover" ) )
		mask |= NODETYPE_COVER;
	else if ( !Q_stricmp( type.c_str() , "patrol" ) )
		mask |= NODETYPE_PATROL;
	else if ( !Q_stricmp( type.c_str() , "sniper" ) )
		mask |= NODETYPE_SNIPER;
	else if ( !Q_stricmp( type.c_str() , "custom" ) )
		mask |= NODETYPE_CUSTOM;
	else if ( !Q_stricmp( type.c_str() , "combat" ) )
		mask |= NODETYPE_COMBAT;
	
	return mask;
}


//
// Editor Setup
//

/*****************************************************************************/
/*QUAKED info_helpernode (1 0 1) (-16 -16 0) (16 16 16) FLEE WORK ANIM COVER PATROL SNIPER CUSTOM COMBAT

NodeType FLEE
Purpose:  Marks this spot as a safe destination for the AI when they flee

Additional Commands for FLEE type Nodes
None at this time


NodeType WORK
Purpose:  Marks this spot as a good place for the AI to work at. 
          The AI will turn to match the angles of helper node, so make sure to angle it appropriately.
          The AI will also run the animation you specify with the "setnodeanim" event and execute the
          thread you specify with the "setnodethread" event

Additional Commands for WORK type Nodes
setnodeanim        -- Sets the animation that the AI will run while on this node
setnodeentrythread -- Sets the thread that the AI will call when they arrive at this node
setnodeexitthread  -- Sets the thread that the AI will call when they leave the node
wait               -- Sets the time at this work node
waitrandom         -- Sets a random waittime from 1 to the time specified
waitforanim        -- Sets the actor to work until his animation is completed


NodeType ANIM
Purpose:  Allows you to specify a "special" animation to be played at this location.  For example, if
          you have a "dive through window" animation that you would like played as the AI moves through
          the node, you can specify it here

Additional Commands for ANIM type Nodes
setnodeanim   -- Sets the animation that the AI will run while on this node
animcount     -- Number of times the anim can be played
animtarget    -- TargetName for a specific entity you wish to be animated
animactive    -- Sets if the animation component is active
                 1 is true ( default )
                 0 is false
                 if animactive is 0, then actors will not change animations at the node

NodeType COVER
Purpose:  Marks this spot as a good place for the AI to use as cover.  The AI will turn to match the angles 
          of the helper node, so make sure to angle it appropriately.  The AI will also use the cover 
          according to the information you specify in the setcovertype and setcoverdir events.

Additional Commands for COVER type Nodes
setcovertype  -- Sets the type of cover at this spot. Valid values are ( crate , wall )                 
setcoverdir   -- Sets the direction that the AI can fire from ( Based Relative to the direction the node is facing )
                 valid values are ( left , right, all )
coveractive   -- Sets if the cover component is active
                 1 is true ( default )
                 0 is false
                 if coveractive is 0, then actors will not use it for cover.


NodeType PATROL
Purpose:  Marks a position in a patrol path.  To be of any value, though, patrol helper nodes must be chained together.
          If you want a full circuit, then you must connect all nodes together.  Any nodes CANNOT be cross linked together.
          I know, I know, it sucks, but unfortunately, due to limits with targetname, it is the way it must be.
          If you do not make a circuit, the AI will stand idle at the last node until it decides to do something else.

Additional Commands for PATROL type Nodes
wait         -- Makes the AI pause at this node for the specifed amount of time
waitrandom   -- Makes the AI pause for a random amount of time (up to a max of the amount specified )
waitforanim  -- Makes the AI pause long enough to complete his animation


NodeType SNIPER
Purpose:  Marks a position as a good sniping position.

Additional Commands for SNIPER type Nodes
wait         -- Specifies a maximum time the AI will sit at this Node
attacktarget -- Specifies a target to kill -- If not specified, will try and snipe any enemies in view
maxkills     -- Specifies the maximum number of kills at this Node


NodeType CUSTOM
Purpose: Marks the node as a custom helper node.  Must be used in conjunction with the customtype command

NodeType COMBAT
Purpose: Marks the node as a general place to do combat.




NodeType 
          
******************************************************************************/







//=============================================================================
//                           HelperNodeController
//=============================================================================
void HelperNodeController::Archive( Archiver &arc )
{
	HelperNode* checkNode;
	
	int num , i;
	
	if ( arc.Saving() )
	{
		num = HelperNodes.NumObjects();
		
		arc.ArchiveInteger( &num );
		
		for ( i = 1 ; i <= num ; i++ )
		{
			checkNode = HelperNodes.ObjectAt( i );
			arc.ArchiveObject( checkNode );
		}
	}
	else
	{
		arc.ArchiveInteger( &num );
		HelperNodes.ClearObjectList();
		HelperNodes.Resize( num );
		
		for ( i = 1 ; i<= num ; i++ )
		{
			checkNode = new HelperNode;	
			arc.ArchiveObject( checkNode );
			HelperNodes.AddObject( checkNode );
		}
		
	}
	
}

//--------------------------------------------------------------
// Name:		CleanupHelperNodeList()
// Class:		HelperNode
//
// Description:	Iterates through the helper node list and cleans
//				it out
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void HelperNode::CleanupHelperNodeList()
{
	HelperNode* checkNode;
	
	for ( int i = HelperNodes.NumObjects() ; i > 0 ; i-- )
	{
		checkNode = HelperNodes.ObjectAt( i );
		if ( checkNode )
		{
			delete checkNode;
			checkNode = NULL;
			HelperNodes.RemoveObjectAt( i );
		}
	}
	
}


waitType_t HelperNode::GetWaitType( const str &waitType )
{
	if ( waitType == "anim" )
		return WAITTYPE_ANIM;
	else if ( waitType == "event" )
		return WAITTYPE_EVENT;
	else if ( waitType == "time" )
		return WAITTYPE_TIME;
	
	assert( "Unknown waitType" );
	return WAITTYPE_ERROR;
}


void HelperNode::SendCommand( Event *ev )
{
	Event *commandEvent;
	int numArgs;
	
	//First make sure we have a user to send 
	//the command event to
	if ( !_user )
		return;
	
	commandEvent = new Event ( EV_HelperNodeCommand );
	
	numArgs = ev->NumArgs();
	for ( int i = 1 ; i <= numArgs ; i++ )
	{
		commandEvent->AddToken( ev->GetToken( i ) );
	}
	
	_user->ProcessEvent( commandEvent );
}


customAnimListEntry_t* HelperNode::GetNextAnimEntryFromList()
{
	int animCount = _customAnimList.NumObjects();
	int index = _customAnimListIndex;
	
	if ( index < animCount  )
		index++;
	
	return _customAnimList.ObjectAt( index );
}

customAnimListEntry_t* HelperNode::GetCurrentAnimEntryFromList()
{
	int index = _customAnimListIndex;
	return _customAnimList.ObjectAt( index );
}

void HelperNode::AddAnimation( Event *ev )
{
	float time;
	if ( ev->NumArgs() > 2 )
		time = ev->GetFloat( 3 );
	else
		time = 0.0f;
	
	AddAnimation(ev->GetString( 1 ) , GetWaitType( ev->GetString( 2 ) ) , time );
}

void HelperNode::AddAnimation( const str &anim , waitType_t waitType , float time )
{
	customAnimListEntry_t* checkEntry;
	
	checkEntry = new customAnimListEntry_t;
	checkEntry->anim = anim;
	checkEntry->waitType = waitType;
	checkEntry->time = time;
	_customAnimList.AddObject( checkEntry );
	
	_usingCustomAnimList = true;
}

bool HelperNode::isAnimListFinished()
{
	return  _customAnimListIndex > _customAnimList.NumObjects();		
}

void HelperNode::NextAnim()
{
	_customAnimListIndex++;
}

//
// Global Functions
//
void AddHelperNodeToList( HelperNode* node )
{
	if ( node )
		HelperNodes.AddUniqueObject( node );
}

void RemoveHelperNodeFromList( HelperNode *node )
{
	HelperNode* checkNode;
	
	for ( int i = HelperNodes.NumObjects() ; i > 0 ; i-- )
	{
		checkNode = HelperNodes.ObjectAt( i );
		if ( checkNode == node )
		{
			delete checkNode;
			checkNode = NULL;
			HelperNodes.RemoveObjectAt( i );
			return;
		}
	}
}

