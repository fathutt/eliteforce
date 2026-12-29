//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/soundman.h                                    $
// $Revision:: 4                                                              $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 8:54a                                                 $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Sound Manager
//

#ifndef __SOUND_MANAGER_H__
#define __SOUND_MANAGER_H__

#include "sim_local.h"
#include "entity.h"

class SoundManager : public Listener
   {
   protected:
      Container<Entity *> soundList;

   public:
      CLASS_PROTOTYPE( SoundManager );

                        SoundManager();
		void              Init( void );
      void              Reset( void );
      void              Load( void );
      void              AddEntity( Entity * ent );
	   virtual void      Archive( Archiver &arc );
   };

inline void SoundManager::Archive
	(
	Archiver &arc
	)

   {
   int               i;
   int               num;

   Listener::Archive( arc );

   if ( arc.Saving() )
      {
      num = soundList.NumObjects();
      arc.ArchiveInteger( &num );
      }
   else
      {
      soundList.ClearObjectList();
      arc.ArchiveInteger( &num );
      soundList.Resize( num );
      }
   for( i = 1; i <= num; i++ )
      {
      if ( arc.Loading() )
         soundList.AddObject( nullptr );
      arc.ArchiveObjectPointer( ( Class ** )soundList.AddressOfObjectAt( i ) );
      }
   }

extern SoundManager SoundMan;

#endif /* __SOUND_MANAGER_H__ */
