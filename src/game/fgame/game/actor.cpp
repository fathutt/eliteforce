//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/actor.cpp                        $
// $Revision:: 557                                                            $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 9:43a                                                 $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
// DESCRIPTION:
// Base class for character AI.
//

#include "_pch_cpp.h"
//#include "g_local.h"
#include "actor.h"
#include "behavior.h"
#include "behaviors_general.h"
#include "behaviors_specific.h"
#include "scriptmaster.h"
#include "doors.h"
#include "gibs.h"
#include "misc.h"
#include "specialfx.h"
#include "object.h"
#include "scriptslave.h"
#include "explosion.h"
#include "misc.h"
#include "PlayerStart.h"
#include "characterstate.h"
#include "weaputils.h"
#include "player.h"
#include "armor.h"
#include "groupcoordinator.hpp"
#include <qcommon/gameplaymanager.h>
#include "teammateroster.hpp"
#include "talk.hpp"
#include "equipment.h"

Container<Actor *> SleepList;                   //All actors in the level that are asleep
Container<Actor *> ActiveList;                  //All actors in the level that are active
Container<Sentient *> TeamMateList;             //Global list of all teammates
Container<BehaviorPackageType_t *> PackageList; //Global list of all behavior packages ( in BehaviorPackages.txt )

extern Container<int> SpecialPathNodes;

Event EV_Actor_SetSelfDetonateModel
   (
   "selfdetonatemodel",
   EV_TIKIONLY,
   "s",
   "modelname",
   "Set the modelname of the explosion to be spawned when an actor self-detonates"
   );

Event EV_Actor_BlindlyFollowPath
	(
	"blindlyfollowpath",
	EV_SCRIPTONLY,
	"sFS",
	"anim_name offset pathnode",
	"Actor walks to specified path node without avoidance or collision"
	);

Event EV_Actor_SetSimplifiedThink
   (
	"setsimplifiedthink",
	EV_DEFAULT,
	"B",
	"boolean",
	"change actor to SimplifiedThink think strategy"
	);

Event EV_Actor_SetActorToActorDamageModifier
   (
	"actortoactordamage",
	EV_DEFAULT,
	"f",
	"modifier",
	"Amount to modifiy damage by 1 is full damage, 0 would be no damage"
	);
Event EV_Actor_OnUse
   (
   "onuse",
	EV_SCRIPTONLY,
	"s",
	"thread_name",
   "Sets the thread to call"
	);

Event EV_Actor_NoUse
   (
	"nouse",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Clears the on use thread"	
	);

Event EV_Actor_ClearCurrentEnemy
   (
	"clearCurrentEnemy",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sets Current Enemy to Null"
	);

Event EV_Actor_SetTargetType
   (
	"setTargetType",
	EV_DEFAULT,
	"i",
	"set_target_type",
	"Set Type of Target (0) Any, (1) Player Only, (2) Actors Only (3) Scripted Only (4) Level_Interaction Triggers Only	"
	);
Event EV_Actor_Sleep
   (
   "sleep",
   EV_DEFAULT,
   NULL,
   NULL,
   "Put the actor to sleep."
   );
Event EV_Actor_Wakeup
	(
	"wakeup",
	EV_SCRIPTONLY,
   NULL,
   NULL,
   "Wake up the actor."
	);
Event	EV_Actor_Fov
	(
	"fov",
	EV_CONSOLE,
	"f",
	"fov",
	"Sets the actor's field of view (fov)."
	);
Event EV_Actor_VisionDistance
	(
	"visiondistance",
	EV_DEFAULT,
	"f",
	"vision_distance",
	"Sets the distance the actor can see."
	);
Event EV_Actor_Start
	(
	"start",
	EV_DEFAULT,
   NULL,
   NULL,
   "Initializes the actor a little, "
	"it is not meant to be called from script."
	);
Event	EV_Actor_Dead
	(
	"dead",
	EV_CODEONLY,
   NULL,
   NULL,
   "Does everything necessary when an actor dies, "
	"it is not meant to be called from script."
	);

Event EV_Actor_SetEnemyType
	(
	"enemytype",
	EV_DEFAULT,
	"s",
	"enemytype",
	"Sets the name of this actor's enemy type."
	);
Event EV_Actor_Swim
	(
	"swim",
	EV_DEFAULT,
	NULL,
	NULL,
	"Specifies actor as being able to swim."
	);
Event EV_Actor_Fly
	(
	"fly",
	EV_DEFAULT,
	"B",
	"fly_bool",
	"Specifies actor as being able to fly (optional bool can turn fly on or off)."
	);
Event EV_Actor_NotLand
	(
	"noland",
	EV_DEFAULT,
	NULL,
	NULL,
	"Specifies actor as not being able to walk on land."
	);

Event EV_Actor_RunThread
	(
	"runthread",
	EV_CODEONLY,
	"s",
	"label",
	"Runs the specified thread."
	);

Event EV_Actor_Statemap
	(
	"statemap",
	EV_DEFAULT,
	"sS",
	"statemap_name state_name",
	"Sets which statemap file to use and optionally what the first state to go to."
	);

Event EV_Actor_MasterStateMap
	(
	"masterstatemap",
	EV_DEFAULT,
	"sS",
	"statemap_name state_name",
	"Sets which masterstatemap file to use and optionally what the first state to go to."
	);

Event EV_Actor_FuzzyEngine
	(
	"fuzzyengine",
	EV_DEFAULT,
	"s",
	"fuzzyengine_name",
	"Sets which fuzzy engine file to use"
	);

Event EV_Actor_SetBehaviorPackage
	(
	"setbehaviorpackage",
	EV_DEFAULT,
	"s",
	"package_name",
	"sets the actor to use the specified behavior package AND sets the masterstate"
	);

Event EV_Actor_UseBehaviorPackage	
	(
	"usebehaviorpackage",
	EV_DEFAULT,
	"s",
	"package_name",
	"sets the actor to use the specified behavior package but does NOT set the master state"
	);

Event EV_Actor_ChildUseBehaviorPackage
	(
	"childusebehaviorpackage",
	EV_DEFAULT,
	"ss",
	"childname package_name",
	"sets the child to use the specified behavior package but does NOT set the master state"
	);

Event EV_Actor_ChildSetAnim
	(
	"childsetanim",
	EV_DEFAULT,
	"ss",
	"childname anim_name",
	"sets the child to play the anim specified"
	);

Event EV_Actor_ChildSuicide
	(
	"childsuicide",
	EV_DEFAULT,
	"s",
	"childname",
	"sets the child to kill itself"
	);

Event EV_Actor_IfEnemyVisible
	(
	"ifenemyvisible",
	EV_SCRIPTONLY,
	"SSSSSS",
	"token1 token2 token3 token4 token5 token6",
	"Process the following command if enemy is visible"
	);
Event EV_Actor_IfNear
	(
	"ifnear",
	EV_SCRIPTONLY,
	"sfSSSSSS",
	"name distance token1 token2 token3 token4 token5 token6",
	"Process the following command if enemy is within specified distance"
	);
Event EV_Actor_ForwardSpeed
	(
	"forwardspeed",
	EV_DEFAULT,
	"f",
	"forwardspeed",
	"Sets the actor's forward speed."
	);
Event EV_Actor_Idle
	(
	"idlestate",
	EV_SCRIPTONLY,
	"S",
	"state_name",
	"Tells the actor to go into idle mode."
	);
Event EV_Actor_LookAt
	(
	"lookat",
	EV_SCRIPTONLY,
	"e",
	"ent",
	"Specifies an entity to look at."
	);
Event EV_Actor_TurnTo
	(
	"turntoangle",
	EV_SCRIPTONLY,
	"f",
	"direction",
	"Specifies the direction to look in."
	);
Event EV_Actor_HeadWatch
	(
	"headwatch",
	EV_SCRIPTONLY,
	"eF",
	"entity_to_watch max_speed",
	"Actor watches the specified entity by turning his head."
	);

Event EV_Actor_HeadAndEyeWatch
	(
	"headandeyewatch",
	EV_SCRIPTONLY,
	"eF",
	"entity_to_watch max_speed",
	"Actor watches the specified entity by turning his eyes,then head."
	);
   
Event EV_Actor_ResetHead
	(
	"resethead",
	EV_DEFAULT,
	"F",
	"max_speed",
	"Actor resets its head back to looking forwards."
	);
Event EV_Actor_EyeWatch
   (
	"eyewatch",
	EV_SCRIPTONLY,
	"eF",
	"entity_to_watch max_speed",
	"Actor watches the specified entity by turning his eyes."
	);
Event EV_Actor_ResetEye
	(
	"reseteyes",
	EV_DEFAULT,
	"F",
	"max_speed",
	"Actor resets its eyes back to looking forwards."
	);

Event EV_Actor_ResetTorso
   (
   "resettorso",
	EV_DEFAULT,
	"f",
	"max_speed",
	"Actor resets its torso to looking forwards"
	);

Event EV_Actor_BehaviorFinished
	(
	"behaviorfinished",
	EV_CODEONLY,
	"iS",
	"behaviorReturnCode behaviorFailureReason",
	"The last behavior finished with the specified "
	"return code and optionally a failure reason."
	"This is sent to controllers of the actor."
	);

Event EV_Actor_ControlLost
	(
	"controlost",
	EV_CODEONLY,
	NULL,
	NULL,
	"Sent to a controller when it loses control."
	);

Event EV_Actor_EndBehavior
	(
	"endbehavior",
	EV_CODEONLY,
	NULL,
	NULL,
	"Ends the current behavior, "
	"it is not meant to be called from script."
	);

Event EV_Actor_EndHeadBehavior
	(
	"endheadbehavior",
	EV_CODEONLY,
	NULL,
	NULL,
	"Ends the current head behavior "
	"it is not meant to be called from script."
	);

Event EV_Actor_EndEyeBehavior
	(
	"endeyebehavior",
	EV_CODEONLY,
	NULL,
	NULL,
	"Ends the current eye behavior "
	"it is not meant to be called from script."
	);

Event EV_Actor_EndTorsoBehavior
   (
	"endtorsobehavior",
	EV_CODEONLY,
	NULL,
	NULL,
	"Ends the current torso behavior "
	"it is not meant to be called from script."
	);
   
Event EV_Actor_NotifyBehavior
	(
	"notifybehavior",
	EV_CODEONLY,
	NULL,
	NULL,
	"Notifies the current behavior of an event,"
	"it is not meant to be called from script."
	);
Event EV_Actor_NotifyHeadBehavior
	(
	"notifyheadbehavior",
	EV_CODEONLY,
	NULL,
	NULL,
	"Notifies the current head behavior of an event"
	"it is not meant to be called from script."
	);
Event EV_Actor_NotifyEyeBehavior
	(
	"notifyeyebehavior",
	EV_CODEONLY,
	NULL,
	NULL,
	"Notifies the current eye behavior of an event"
	"it is not meant to be called from script."
	);   

Event EV_Actor_NotifyTorsoBehavior
   (
   "notifytorsobehavior",
	EV_CODEONLY,
	NULL,
	NULL,
	"Notifies the current torso behavior of an event"
	"it is not meant to be called from script."
	);
Event EV_Actor_FallToDeath
   (
	"falltodeath",
	EV_SCRIPTONLY,
	"fffsssF",
	"forwardmove sidemove speed startanim fallanim deathanim anim_delay",
	"makes an actor fall to his death"
	);

Event EV_Actor_WalkTo
	(
	"walkto",
	EV_DEFAULT,
	"sSFF",
	"pathnode anim_name force maxfailures",
	"Actor walks to specified path node"
	);

Event EV_Actor_WalkWatch
	(
	"walkwatch",
	EV_SCRIPTONLY,
	"seS",
	"pathnode entity anim_name",
	"Actor walks to specified path node and watches the specified entity"
	);

Event EV_Actor_WarpTo
	(
	"warpto",
	EV_SCRIPTONLY,
	"s",
	"node_name",
	"Warps the actor to the specified node"
	);
Event EV_Actor_JumpTo
	(
	"jumpto",
	EV_SCRIPTONLY,
	"sFF",
	"pathnode_or_entity launchAngle dummy_arg",
	"Actor jumps to specified path node"
	);
Event EV_Actor_PickupEnt
	(
	"pickupent",
	EV_DEFAULT,
	"es",
	"entity_to_pickup pickup_anim_name",
	"Makes actor pick up the specified entity"
	);
Event EV_Actor_ThrowEnt
	(
	"throwent",
	EV_DEFAULT,
	"s",
	"throw_anim_name",
	"Makes actor throw the entity in hands"
	);
Event EV_Actor_Anim
	(
	"anim",
	EV_DEFAULT,
	"s",
	"anim_name",
	"Starts the PlayAnim behavior."
	);
Event EV_Actor_SetAnim
	(
	"setanim",
	EV_DEFAULT,
	"sF",
	"anim_name animationRate",
	"Sets the animation directly."
	);
Event EV_Actor_Attack
	(
	"attack",
	EV_SCRIPTONLY,
	"eB",
	"ent force",
	"Makes the actor attack the specified entity."
	);
Event EV_Actor_AttackPlayer
	(
	"attackplayer",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Makes enemies of all the players."
	);
Event EV_Actor_ReserveNode
	(
	"reservenode",
	EV_CODEONLY,
	"vf",
	"pos time",
	"Reserves a path node for the specified amount of time."
	);
Event EV_Actor_ReleaseNode
	(
	"releasenode",
	EV_CODEONLY,
	"v",
	"pos",
	"Releases a path node from being reserved."
	);
Event EV_Actor_IfCanHideAt
	(
	"ifcanhideat",
	EV_SCRIPTONLY,
	"vSSSSSS",
	"pos token1 token2 token3 token4 token5 token6",
	"Processes command if actor can hide at specified position."
	);
Event EV_Actor_IfEnemyWithin
	(
	"ifenemywithin",
	EV_SCRIPTONLY,
	"fSSSSSS",
	"distance token1 token2 token3 token4 token5 token6",
	"Processes command if actor is within distance of its current enemy."
	);
Event EV_Actor_Remove
	(
	"remove_useless",
	EV_CODEONLY,
	NULL,
	NULL,
	"Removes a useless dead body from the game."
	);
Event EV_Actor_Melee
	(
	"melee",
	EV_DEFAULT,
	"FSSVFIF",
	"damage tag_name means_of_death attack_vector knockback use_pitch_to_enemy attack_min_height",
	"Makes the actor do a melee attack. "
	"attack_vector = width length height"
	);
Event EV_Actor_PainThreshold
	(
	"painthreshold",
	EV_TIKIONLY,
	"f",
	"pain_threshold",
	"Sets the actor's pain threshold."
	);
Event EV_Actor_SetKillThread
	(
	"killthread",
	EV_SCRIPTONLY,
	"s",
	"kill_thread",
	"Sets the actor's kill thread."
	);
Event EV_Actor_EyePositionOffset
	(
	"eyeoffset",
	EV_TIKIONLY,
	"v",
	"eyeoffset",
	"Sets the actor's eye position."
	);
Event EV_Actor_DeathFade
	(
	"deathfade",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor fade when dead."
	);
Event EV_Actor_DeathEffect
(
	"deathEffect",
	EV_DEFAULT,
	"s",
	"deathEffectName",
	"Displays a display effect instead of fading, shrinking, etc."
);
Event EV_Actor_DeathShrink
	(
	"deathshrink",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor shrink when dead."
	);
Event EV_Actor_DeathSink
	(
	"deathsink",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor sink into the ground when dead."
	);
Event EV_Actor_StaySolid
	(
	"staysolid",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor stay solid after death."
	);
Event EV_Actor_NoChatter
	(
	"nochatter",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor not chatter."
	);
Event EV_Actor_TurnSpeed
	(
	"turnspeed",
	EV_DEFAULT,
	"f",
	"turnspeed",
	"Sets the actor's turnspeed."
	);
Event EV_Actor_SetActorFlag
	(
	"setactorflag",
	EV_DEFAULT,
	"sB",
	"flag_name flag_bool",
	"Sets an Actor's flag"
	);

Event EV_Actor_SetNotifyFlag
   (
   "setnotifyflag",
   EV_DEFAULT,
   "sB",
   "flag_name flag_bool",
   "Sets an Actor's Notify Flag"
   );

Event EV_Actor_SetVar
	(
	"setvar",
	EV_DEFAULT,
	"ss",
	"var_name var_value",
	"Sets a variable"
	);

Event EV_Actor_PersistData
	(
	"persistData",
	EV_CODEONLY,
	"ss",
	"var_name var_value",
	"Sets a persistant variable"
	);

Event EV_Actor_SetVarTime
	(
	"setvartime",
	EV_CODEONLY,
	"s",
	"var_name",
	"Sets the variable name to the current level time"
	);

Event EV_Anim_Done
	(
	"anim_done",
	EV_CODEONLY,
	NULL,
	NULL,
	"Called when the actor's animation is done, "
	"it is not meant to be called from script."
	);
Event EV_Torso_Anim_Done
   (
	"torso_anim_done",
	EV_CODEONLY,
	NULL,
	NULL,
	"Called when actor's torso anim is done, "
	"If you call this from script, I will hunt you down, and end you"
	);
Event EV_Posture_Anim_Done
	(
	"posture_anim_done",
	EV_CODEONLY,
	NULL,
	NULL,
	"Called when a posture animation is done"
	);

Event EV_Actor_ProjAttack
	(
	"proj",
	EV_DEFAULT,
	"ssIBFFBF",
	"tag_name projectile_name number_of_tags arc_bool speed offset lead spread",
	"Fires a projectile from the actor towards the current enemy."
	);
Event EV_Actor_BulletAttack
	(
	"bullet",
	EV_DEFAULT,
	"sbffsvF",
	"tag_name use_current_pitch damage knockback means_of_death spread range",
	"Fires a bullet from the actor from the specified tag towards the current enemy."
	);
Event EV_Actor_RadiusAttack
   (
   "radiusattack",
   EV_DEFAULT,
   "ssfffb",
   "tag_name means_of_death damage radius knockback constant_damage",
   "Does a radius attack from the tag name"
   );

Event EV_Actor_Active
	(
	"active",
	EV_SCRIPTONLY,
	"i",
	"active_flag",
	"Specifies whether the actor's is active or not."
	);
Event EV_Actor_SpawnGib
	(
	"spawngib",
	EV_DEFAULT,
	"vffssSSSSSSSS",
	"offset final_pitch width cap_name surface_name1 surface_name2 surface_name3 surface_name4 surface_name5 surface_name6 surface_name7 surface_name8 surface_name9" ,
	"Spawns a body part."
	);
Event EV_Actor_SpawnGibAtTag
	(
	"spawngibattag",
	EV_DEFAULT,
	"sffssSSSSSSSS",
	"tag_name final_pitch width cap_name surface_name1 surface_name2 surface_name3 surface_name4 surface_name5 surface_name6 surface_name7 surface_name8 surface_name9" ,
	"Spawns a body part."
	);
Event EV_Actor_SpawnNamedGib
	(
	"spawnnamedgib",
	EV_DEFAULT,
	"ssff",
	"gib_name tag_name final_pitch width",
	"Spawns a body named gib."
	);
Event EV_Actor_SpawnBlood
	(
	"spawnblood",
	EV_DEFAULT,
	"ssB",
	"blood_name tag_name use_last_spawn_result" ,
	"Spawns blood at the specified tag."
	);
Event EV_Actor_AIOn
	(
	"ai_on",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Turns the AI on for this actor."
	);
Event EV_Actor_AIOff
	(
	"ai_off",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Turns the AI off for this actor."
	);
Event EV_Actor_RespondTo
   (
	"respondto",
	EV_DEFAULT,
	"sb",
	"stimuli respond",
	"sets AI response to stimuli"
	);

Event EV_Actor_PermanentlyRespondTo
   (
	"permanentrespondto",
	EV_TIKIONLY,
	"sb",
	"stimuli respond",
	"sets AI response to stimuli"
	);

Event EV_Actor_SetIdleThread
	(
	"setidlethread",
	EV_SCRIPTONLY,
	"s",
	"thread",
	"Sets the thread that will be run if this actor gets back to the idle state again."
	);
Event EV_Actor_SetMaxInactiveTime
	(
	"max_inactive_time",
	EV_DEFAULT,
	"f",
	"max_inactive_time",
	"Sets the maximum amount of time an actor will stay idle before going to sleep.\n"
	"Also sepecifies the maximum amount of time an actor will keep looking for an\n"
	"enemy that the actor can no longer see."
	);
Event EV_ActorRegisterParts
	(
	"register_parts",
	EV_CODEONLY,
	"ei",
	"entity forward",
	"Registers the passed in part as another part of this actor and specifies\n"
	"whether or not to forward this message to the other parts."
	);
Event EV_ActorRegisterSelf
	(
	"register_self",
	EV_CODEONLY,
	NULL,
	NULL,
	"Starts registration process for multi-entity actors"
	);
Event EV_ActorName
	(
	"name",
	EV_DEFAULT,
	"s",
	"name",
	"Specifies the name of this actor type."
	);
Event EV_ActorPartName
	(
	"part_name",
	EV_TIKIONLY,
	"s",
	"part_name",
	"Specifies the name of this part (implying that this is a multi-part creature."
	);
Event EV_ActorSetupTriggerField
	(
	"trigger_field",
	EV_TIKIONLY,
	"vv",
	"min max",
	"Specifies to create a trigger field around the actor of the specified size."
	);
Event EV_ActorTriggerTouched
	(
	"trigger_touched",
	EV_CODEONLY,
	"e",
	"ent",
	"Notifies the actor that its trigger field has been touched."
	);

Event EV_ActorIncomingProjectile
	(
	"incoming_proj",
	EV_CODEONLY,
	"e",
	"ent",
	"Notifies the actor of an incoming projectile."
	);
Event EV_ActorSpawnActor
	(
	"spawnactor",
	EV_DEFAULT,
	"ssibffFBF",
	"model_name tag_name how_many attack width height spawn_offset force add_height",
	"Spawns the specified number of actors."
	);
Event EV_ActorSpawnActorAboveEnemy
   (
	"spawnactoraboveenemy",
	EV_DEFAULT,
	"sibfff",
	"model_name how_many attack width height how_far",
	"Spawns actors above current enemy"
	);

Event EV_ActorSpawnActorAtLocation
	(
	"spawnactoratlocation",
	EV_DEFAULT,
	"ssibff",
	"model_name pathnode_name how_many_path_nodes attack width height",
	"Spawns the specified actor at the specified pathnode."
	);
Event EV_Actor_AddDialog
	(
	"dialog",
	EV_DEFAULT,
	"sSSSSSS",
	"alias token1 token2 token3 token4 token5 token6",
	"Add a dialog to this sentient."
	);

Event EV_Actor_DialogDone
	(
	"dialogdone",
	EV_CODEONLY,
	NULL,
	NULL,
	"Called when the sentient's dialog is done, "
	"it is not meant to be called from script."
	);

Event EV_Actor_PlayDialog
	(
	"playdialog",
	EV_DEFAULT,
	"SFFBBSE",
	"sound_file volume min_dist headDisplay do_talk state_name user",
	"Plays a dialog."
	);
Event EV_Actor_StopDialog
	(
	"stopdialog",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Stops the actor's dialog."
	);

Event EV_Actor_BroadcastDialog
	(
	"broadcastdialog",
	EV_CODEONLY,
	"s",
	"context",
	"Broadcasts a context dialog"
	);

Event EV_Actor_BranchDialog
	(
	"branchdialog",
	EV_DEFAULT,
	"s",
	"dialogName",
	"Presents a branch dialog to the player."
	);
Event EV_Actor_AllowTalk
	(
	"allowtalk",
	EV_DEFAULT,
	"i",
	"allow_bool",
	"Sets whether or not the actor will bother to talk to the player."
	);
Event EV_Actor_AllowHangBack
	(
	"allowhangback",
	EV_DEFAULT,
	"i",
	"allow_bool",
	"Sets whether or not the actor will bother to hang back."
	);
Event EV_Actor_SolidMask
	(
	"solidmask",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor use a solid mask."
	);
Event EV_Actor_NotSolidMask
	(
	"notsolidmask",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor use a nonsolid mask."
	);
Event EV_Actor_NoMask
	(
	"nomask",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor use a mask of 0."
	);
Event EV_Actor_SetMask
	(
	"setmask",
	EV_DEFAULT,
	"s",
	"mask_name",
	"Sets the actor's mask to the specified mask."
	);
Event EV_Actor_Pickup
	(
	"actor_pickup",
	EV_TIKIONLY,
	"s",
	"tag_name",
	"Makes the actor pickup current pickup_ent (should only be called from a tiki)."
	);
Event EV_Actor_Throw
	(
	"actor_throw",
	EV_TIKIONLY,
	"s",
	"tag_name",
	"Makes the actor throw whatever is in its hand (should only be called from a tiki)."
	);
Event EV_Actor_DamageOnceStart
	(
	"damage_once_start",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Makes the actor only do melee damage at most once during this attack."
	);
Event EV_Actor_DamageOnceStop
	(
	"damage_once_stop",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Specifies that the actor is done with the damage once event."
	);
Event EV_Actor_DamageEnemy
	(
	"damageenemy",
	EV_DEFAULT,
	"fS",
	"damage model",
	"Damages the current enemy by the specified amount."
	);
Event EV_Actor_DamageSelf
   (
	"damageself",
	EV_DEFAULT,
	"fs",
	"damage means_of_death",
	"Damages Self"
	);
Event EV_Actor_TurnTowardsEnemy
	(
	"turntowardsenemy",
	EV_SCRIPTONLY,
	"f",
	"angle",
	"Turns the actor towards the current enemy."
	);
Event EV_Actor_TurnTowardsPlayer
   (
	"turntowardsplayer",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Turns the actor towards the player."
	);

Event EV_Actor_TurnTowardsEntity
	(
	"turntowardsentity",
	EV_SCRIPTONLY,
	"e",
	"entity",
	"Turns the actor towards the entity"
	);

Event EV_Actor_Suicide
	(
	"suicide",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor commit suicide."
	);
Event EV_Actor_GotoNextStage
	(
	"gotonextstage",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor goto his next stage."
	);
Event EV_Actor_GotoPrevStage
	(
	"gotoprevstage",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor goto his previous stage."
	);
Event EV_Actor_GotoStage
	(
	"gotostage",
	EV_DEFAULT,
	"i",
	"stage_number",
	"Makes the actor goto the specified stage."
	);
Event EV_Actor_GetStage
	(
	"getstage",
	EV_SCRIPTONLY,
	"@f",
	"Result",
	"Returns this actors current stage."
	);
Event EV_Actor_NotifyOthersAtDeath
	(
	"notifyothersatdeath",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor notify other actors of the same type when killed."
	);
Event EV_Actor_SetBounceOff
	(
	"bounceoff",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes projectiles bounce off of actor (if they can't damage actor)."
	);
Event EV_Actor_SetHaveThing
	(
	"havething",
	EV_DEFAULT,
	"ib",
	"thing_number have_bool",
	"Sets whether or not the actor has this thing number."
	);

Event EV_Actor_SetUseGravity
	(
	"usegravity",
	EV_DEFAULT,
	"b",
	"use_gravity",
	"Tells the actor whether or not to use gravity for this animation."
	);
Event EV_Actor_SetDeathSize
	(
	"deathsize",
	EV_TIKIONLY,
	"vv",
	"min max",
	"Sets the actors new size for death."
	);
Event EV_Actor_Fade
	(
	"actorfade",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor fade out."
	);
Event EV_Actor_AttackMode
	(
	"attackmode",
	EV_SCRIPTONLY,
	"b",
	"attack_bool",
	"Makes the actor go directly into attacking the player if bool is true."
	);
Event EV_Actor_BounceOff
	(
	"bounceoffevent",
	EV_CODEONLY,
	"v",
	"object_origin",
	"Lets the actor know something just bounces off of it."
	);
Event EV_Actor_SetBounceOffEffect
	(
	"bounceoffeffect",
	EV_DEFAULT,
	"s",
	"bounce_off_effect_name",
	"Sets the name of the effect to play when something bounces off the actor."
	);
Event EV_Actor_AddSpawnItem
	(
	"spawnitem",
	EV_DEFAULT,
	"s",
	"spawn_item_name",
	"Adds this names item to what will be spawned when this actor is killed."
	);
Event EV_Actor_SetSpawnChance
	(
	"spawnchance",
	EV_DEFAULT,
	"f",
	"spawn_chance",
	"Sets the chance that this actor will spawn something when killed."
	);
Event EV_Actor_ClearSpawnItems
	(
	"clearspawnitems",
	EV_DEFAULT,
	NULL,
	NULL,
	"Clears the list of items to spawn when this actor is killed."
	);
Event EV_Actor_SetAllowFall
	(
	"allowfall",
	EV_DEFAULT,
	"B",
	"allow_fall_bool",
	"Makes the actor ignore falls when trying to move."
	);
Event EV_Actor_SetCanBeFinishedBy
	(
	"canbefinishedby",
	EV_TIKIONLY,
   "sSSSSS",
   "mod1 mod2 mod3 mod4 mod5 mod6",
   "Adds to the can be finished by list for this actor."
	);
Event EV_Actor_SetFeetWidth
	(
	"feetwidth",
	EV_TIKIONLY,
   "f",
   "feet_width",
   "Sets the width of the feet for this actor if different than the bounding box size."
	);
Event EV_Actor_SetCanWalkOnOthers
	(
	"canwalkonothers",
	EV_DEFAULT,
   NULL,
   NULL,
   "Allows the actor to walk on top of others."
	);
Event EV_Actor_Push
	(
	"push",
	EV_CODEONLY,
   "v",
   "dir",
   "Pushes the actor in the specified direction."
	);
Event EV_Actor_Pushable
	(
	"pushable",
	EV_DEFAULT,
   "B",
   "flag",
   "Sets whether or not an actor can be pushed out of the way."
	);
Event EV_Actor_ChargeWater
	(
	"chargewater",
	EV_DEFAULT,
   "ff",
   "damage range",
   "Does a charge water attack."
	);
Event EV_Actor_SendCommand
	(
	"sendcommand",
	EV_CODEONLY,
   "ss",
   "command part_name",
   "Sends a command to another one of its parts."
	);

Event EV_Actor_SetTargetable
	(
	"targetable",
	EV_DEFAULT,
   "b",
   "should_target",
   "Sets whether or not this actor should be targetable by the player."
	);
Event EV_Actor_ChangeType
	(
	"changetype",
	EV_DEFAULT,
   "s",
   "new_model_name",
   "Changes the actor to the specified new type of actor."
	);
Event EV_Actor_IgnoreMonsterClip
	(
	"ignoremonsterclip",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor ignore monster clip brushes."
	);
Event EV_Actor_MinimumMeleeHeight
	(
	"minmeleeheight",
	EV_DEFAULT,
	"f",
	"minimum_height",
	"Sets the minimum height a melee attack has to be to hurt the actor."
	);
Event EV_Actor_SetDamageAngles
	(
	"damageangles",
	EV_DEFAULT,
	"f",
	"damage_angles",
	"Sets the the angles where the actor can be hurt (like fov)."
	);
Event EV_Actor_Immortal
	(
	"immortal",
	EV_DEFAULT,
	"b",
	"immortal_bool",
	"Sets whether or not the actor is immortal or not."
	);
Event EV_Actor_SetDieCompletely
	(
	"diecompletely",
	EV_DEFAULT,
	"b",
	"die_bool",
	"Sets whether or not the actor dies completely (if he doesn't he mostly just"
	"  runs his kill_thread)."
	);
Event EV_Actor_SetBleedAfterDeath
	(
	"bleed_after_death",
	EV_DEFAULT,
	"b",
	"bleed_bool",
	"Sets whether or not the actor will bleed after dying."
	);
Event EV_Actor_IgnorePlacementWarning
	(
	"ignore_placement_warning",
	EV_DEFAULT,
	"s",
	"warning_string",
	"Makes the specified placement warning not get printed for this actor."
	);
Event EV_Actor_SetIdleStateName
	(
	"set_idle_state_name",
	EV_SCRIPTONLY,
	"s",
	"new_idle_state_name",
	"Sets the actor's new idle state name."
	);
Event EV_Actor_SetNotAllowedToKill
	(
	"not_allowed_to_kill",
	EV_DEFAULT,
	NULL,
	NULL,
	"Player fails the level if he kills an actor with this set."
	);

Event EV_Actor_IgnoreWater
	(
	"ignorewater",
	EV_DEFAULT,
	"b",
	"ignore_water_bool",
	"Sets whether or not this actor will ignore water when moving."
	);

Event EV_Actor_SimplePathfinding
	(
	"simplepathfinding",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor use simplier path finding."
	);
Event EV_Actor_NoPainSounds
	(
	"nopainsounds",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor not broadcast sounds (AI stimuli) when taking pain or killed."
	);
Event EV_Actor_BroadcastAlert
	(
	"alertevent",
	EV_DEFAULT,
	"F",
	"soundRadius",
	"Alerts Entities within the radius of the enemy's location."
	);

Event EV_Actor_UpdateBossHealth
	(
	"updatebosshealth",
	EV_DEFAULT,
	"BB",
	"updateFlag forceOn",
	"Tells the actor to update the bosshealth cvar each time it thinks."
	);
Event EV_Actor_SetMaxBossHealth
	(
	"maxbosshealth",
	EV_DEFAULT,
	"f",
	"max_boss_health",
	"Sets the actor's max boss health."
	);
Event EV_Actor_IgnorePainFromActors
	(
	"ignorepainfromactors",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes this actor ignore pain from other actors."
	);
Event EV_Actor_DamageAllowed
	(
	"damageallowed",
	EV_DEFAULT,
	"b",
	"damage_allowed",
	"Turns melee damage on and off."
	);
Event EV_Actor_SetEmotion
	(
	"emotion",
	EV_DEFAULT,
	"S",
	"expression_name",
	"Sets the actors current emotion."
	);
Event EV_Actor_ReturnProjectile
   (
	"returnproj",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Returns a projectile to the current enemy"
	);
Event EV_Actor_SetRadiusDialogRange
   (
	"setradiusdialogrange",
	EV_DEFAULT,
	"f",
	"range",
	"Sets the range for playing radius dialog"
	);

Event EV_Actor_SetDialogMode
   (
	"setdialogmode",
	EV_DEFAULT,
	"s",
	"mode_type",
	"Sets the Dialog Mode for the actor, valid values are 'anxious', 'normal', or 'ignore'"
	);

Event EV_Actor_DialogAnimDone
   (
	"dialoganimdone",
	EV_CODEONLY,
	NULL,
	NULL,
	"Not meant to be called from script -- So DONT FREAKIN DO IT!!!!"
	);

Event EV_Actor_SetEyeAngleConstraints
   (
	"seteyeangleconstraints",
	EV_TIKIONLY,
	"ffff",
	"min_eye_yaw_angle max_eye_yaw_angle min_eye_pitch_angle max_eye_pitch_angle",
	"Sets the constraints on eye movement"
	);

Event EV_Actor_SetActivateThread
   (
	"setactivatethread",
	EV_SCRIPTONLY,
	"s",
	"thread_name",
	"Sets the thread to call when the AI Activates"
	);

Event EV_Actor_SetValidTarget
   (
	"setvalidtarget",
	EV_DEFAULT,
	"b",
	"valid_target",
	"Sets whether or not actor is valid target in actor to actor confrontations"
	);

Event EV_Actor_SetAlertThread
   (
	"setalertthread",
	EV_SCRIPTONLY,
	"s",
	"thread_name",
	"sets a thread to be called when AI goes to alert"
	);

Event EV_Actor_RunAlertThread
   (
	"runalertthread",
	EV_CODEONLY,
	NULL,
	NULL,
	"runs an actors alert thread - NOT MEANT TO BE CALLED FROM SCRIPT"
	);

Event EV_Actor_CheckActorDead
   (
	"checkactordead",
	EV_SCRIPTONLY,
	"@ie",
	"dead_bool entity_to_check",
	"checks if an actor is dead"
	);

Event EV_Actor_EnemyActorFlag
   (
	"setenemyactorflag",
	EV_SCRIPTONLY,
	"sB",
	"flag_name flag_bool",
	"Sets an Actor's flag"
	);

Event EV_Actor_EnemyAIOn
   (
	"enemyaion",
	EV_CODEONLY,
	NULL,
	NULL,
	"turns on the current enemy AI"
	);

Event EV_Actor_EnemyAIOff
   (
	"enemyaioff",
	EV_CODEONLY,
	NULL,
	NULL,
	"turns off the current enemy AI"
	);

Event EV_Actor_AttachCurrentEnemy
   (
	"attachcurrentenemy",
	EV_CODEONLY,
	"s",
	"bone",
	"attach current enemy to the given bone"
	);

Event EV_Actor_AttachActor
   (
	"attachactor",
	EV_DEFAULT,
	"sss",
	"model targetname bone",
	"attach actor to the given bone"
	);

Event EV_Actor_SetEnemyAttached
   (
	"setenemyattached",
	EV_DEFAULT,
	"b",
	"attached",
	"sets whether or not the current enemy is attached -- Quetzal Specific"
	);

Event EV_Actor_PickUpThrowObject
   (
	"pickupthrowobject",
	EV_SCRIPTONLY,
	"s",
	"bone",
	"bone to attach object to"
	);

Event EV_Actor_TossThrowObject
   (
	"tossthrowobject",
	EV_DEFAULT,
	"ff",
	"speed gravity",
	"throws a throw object"
	);

Event EV_Actor_SetTurretMode
   (
	"setturretmode",
	EV_DEFAULT,
	"b",
	"on_off",
	"sets turret mode on or off"
	);

Event EV_Actor_SetHitscanResponseChance
   (
	"sethitscanresponse",
	EV_DEFAULT,
	"f",
	"chance",
	"sets chance an actor will respond to hitscan attacks"
	);

Event EV_Actor_SetWeaponReady
   (
	"setweaponready",
	EV_DEFAULT,
	"b",
	"ready",
	"sets if the actor has its weapon ready or not"
	);

Event EV_Actor_SetOnDamageThread
   (
	"actorondamage",
	EV_SCRIPTONLY,
	"sI",
	"thread_name damage_threshold",
	"sets the thread that is called when actor is damaged"
	);

Event EV_Actor_SetTimeBetweenSleepChecks
   (
	"timebetweensleepchecks",
	EV_SCRIPTONLY,
	"f",
	"delay",
	"sets the time between tests to see if the actor should sleep"
	);

Event EV_Actor_SetAimLeadFactors
	(
	"setaimleadfactors",
	EV_DEFAULT,
	"ff",
	"minLeadFactor maxLeadFactor",
	"sets the lead factor for projectile aiming; 0 = don't lead, 1 = perfect lead"
	);

Event EV_Actor_SetActorType
   (
	"actortype",
	EV_DEFAULT,
	"s",
	"actor_type",
	"sets the actortype"
	);

Event EV_Actor_RegisterBehaviorPackage
	(
	"registerpackage",
	EV_TIKIONLY,
	"s",
	"package_name",
	"registers a behavior package"
	);

Event EV_Actor_UnregisterBehaviorPackage
   (
	"unregisterpackage",
	EV_TIKIONLY,
	"s",
	"package_name",
	"unregisters a behavior package"
	);

Event EV_Actor_SetBehaviorPackageTendency
   (
   "setpackagetendency",
   EV_DEFAULT,
   "sf",
   "package_name tendency",
   "sets the tendency to execute the behavior package"
   );

Event EV_Actor_SetAbsoluteMaxRange
   (
	"setabsolutemaxrange",
	EV_DEFAULT,
	"f",
	"absolute_max_range",
	"sets the absolute maximum range the actor will get from an entity"
	);

Event EV_Actor_SetAbsoluteMinRange
	(
	"setabsoluteminrange",
	EV_DEFAULT,
	"f",
	"absolute_min_range",
	"sets the absolute minimum range the actor will get from an entity" 
	);

Event EV_Actor_SetPreferredMaxRange
	(
	"setpreferredmaxrange",
	EV_DEFAULT,
	"f",
	"preferred_max_range",
	"sets the preferred maximum range the actor would like to be from an entity"
	);

Event EV_Actor_SetPreferredMinRange
   (
	"setpreferredminrange",
	EV_DEFAULT,
	"f",
	"preferred_min_range",
	"sets the preferred minimum range the actor would like to be from an entity"
	);

Event EV_Actor_DebugStates
   (
	"debugstates",
	EV_CODEONLY,
	"i",
	"debug_state",
	"sets debug level for actor statemachine"
	);

Event EV_Actor_SetHeadWatchTarget
   (
   "headwatchtarget",
   EV_SCRIPTONLY,
   "sf",
   "target speed",
   "sets the headwatch target... currently to enemy or none"
   );
Event EV_Actor_SetHeadTwitch
   (
   "headTwitch",
   EV_SCRIPTONLY,
   "b",
   "bool",
   "Sets whether or not the head should twitch."
   );

Event EV_Actor_SetFuzzyEngineActive
   (
   "fuzzyengineactive",
   EV_DEFAULT,
   "b",
   "active",
   "sets the fuzzy engine active or not"
   );

//
// Waypoint stuff
//
Event EV_Actor_FollowWayPoints
	(
	"followwaypoints",
	EV_SCRIPTONLY,
	"sS",
	"waypointnode_name starting_anim_name",
	"Makes an actor follow a waypoint path starting at , starting at the start_point"
	);


Event EV_Actor_Disable
	(
	"disable",
	EV_DEFAULT,
	"i",
	"disable_flag",
	"disable actor ( 1 ) or not disable actor ( 0 )"
	);

Event EV_Actor_Cripple
   (
   "cripple",
   EV_DEFAULT,
   "i",
   "cripple_flag",
   "cripple actor ( 1 ) or not cripple actor ( 0 )"
   );

Event EV_Actor_In_Alcove
	(
	"in_alcove",
	EV_DEFAULT,
	"i",
	"in_alcove_flat",
	"in alcove ( 1 ) or not in alcove ( 0 )"
	);

//
// Weapon stuff
//
Event EV_Actor_GiveActorWeapon
   (
	"giveactorweapon",
	EV_DEFAULT,
	"sI",
	"weapon amount",
	"Gives a weapon to an actor"
	);

Event EV_Actor_RemoveActorWeapon
   (
	"removeactorweapon",
	EV_DEFAULT,
	"s",
	"weapon",
	"removes an actors weapon"
	);

Event EV_Actor_UseWeapon
   (
	"useactorweapon",
	EV_TIKIONLY,
	"sS",
	"weapon hand",
	"Makes the specified weapon active for the actor \n"
	"If they have the weapon"
	);

Event EV_Actor_SetMovementMode
   (
   "movementmode",
   EV_DEFAULT,
   "s",
   "movment_mode",
   "sets the movment mode of the actor"
   );

Event EV_Actor_ResetMoveDir
   (
   "resetmovedir",
   EV_CODEONLY,
   NULL,
   NULL,
   "Resets and resyncs movedir with animdir"
   );

Event EV_Actor_SetNodeID
   (
   "setnodeid",
   EV_SCRIPTONLY,
   "i",
   "id_number",
   "Sets the ID number of the helper nodes that this actor can use"
   );

//
// Personality Stuff
//

Event EV_Actor_SetAggressiveness
   (
   "aggressive",
   EV_DEFAULT,
   "f",
   "aggressiveness",
   "sets the aggressiveness of the actor... valid range between 0 and 1"
   );

Event EV_Actor_SetTalkiness
   (
   "talkiness",
   EV_DEFAULT,
   "f",
   "talkiness",
   "sets the talkiness of the actor... valid range between 0 and 1"
   );

Event EV_Actor_SetTendency
   (
   "settendency",
   EV_DEFAULT,
   "sf",
   "name value",
   "Sets a tendency for the actor"
   );

Event EV_Actor_SetFloatProperty
	(
	"setfloatproperty",
	EV_DEFAULT,
	"sf",
	"name value",
	"Sets a float property on the actor"
	);

Event EV_Actor_SetGroupNumber
   (
   "groupnumber",
   EV_DEFAULT,
   "i",
   "group_number",
   "sets the group number of the actor"
   );

Event EV_Actor_Blink
   (
   "blink",
   EV_DEFAULT,
   "b",
   "shouldBlink",
   "Sets whether or not the actor should blink"
   );

Event EV_Actor_ClearArmorAdapations
   (
   "cleararmoradaptions",
   EV_SCRIPTONLY,
   NULL,
   NULL,
   "clears armor adaptions"
   );

Event EV_Actor_SetFollowTarget
   (
   "followtarget",
   EV_SCRIPTONLY,
   "e",
   "entity_to_follow",
   "Sets the following target for the actor"
   );

Event EV_Actor_SetFollowRange
   (
   "followrange",
   EV_SCRIPTONLY,
   "f",
   "maxRange",
   "Sets a range that the target considers _close enough_ while following"
   );

Event EV_Actor_SetFollowRangeMin
	(
	"followrangemin",
	EV_SCRIPTONLY,
	"f",
	"minRange",
	"Sets a minimum range for following"
	);

Event EV_Actor_SetCombatFollowRange
   (
   "followcombatrange",
   EV_SCRIPTONLY,
   "f",
   "maxRange",
   "Sets a range that the target considers _close enough_ while following in a combat situation"
   );

Event EV_Actor_SetCombatFollowRangeMin
	(
	"followcombatrangemin",
	EV_SCRIPTONLY,
	"f",
	"minRange",
	"Sets a minimum range for following in a combat situation"
	);

Event EV_Actor_SetSteeringDirectionPreference
   (
   "steeringdirectionpreference",
   EV_SCRIPTONLY,
   "s",
   "preference",
   "Sends a string to define the way actors will turn when avoiding obstacles"
   );

Event EV_Actor_SetStickToGround
   (
   "setsticktoground",
   EV_DEFAULT,
   "b",
   "stick",
   "Sets a bool that determines whether the actor ground follows"
   );

Event EV_Actor_SetDialogMorphMult
   (
   "dialogMorphMult",
   EV_DEFAULT,
   "f",
   "dialogMorphMult",
   "Sets the multiplier for all dialog morphs for this actor."
   );

// Context Dialog Context Events
Event EV_ContextDialog_InContext
   (
   "incontext",
   EV_CODEONLY,
   "s",
   "context",
   "Used to start a context dialog"
   );

Event EV_ContextDialog_IgnoreNextContext
	(
	"ignorenextcontext",
	EV_CODEONLY,
	"bs",
	"flag context",
	"Makes the actor ignore the next context event it receives"
	);

Event EV_Actor_ForceSetClip
	(
	"forcesetclip",
	EV_CODEONLY,
	NULL,
	NULL,
	"Makes the actor set his contents to setclip"
	);

Event EV_Actor_WhatAreYouDoing
	(
	"whatareyoudoing",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor print a bunch of debug state info to the console" 
	);

Event EV_Actor_WhatsWrong
	(
	"whatswrong",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor print the current behaviors failure reaon to the console"
	);

Event EV_Actor_PutawayWeapon
	(
	"putawayweapon",
	EV_DEFAULT,
   "S",
   "hand",
   "Deactivate the weapon in the specified hand."
	);

Event EV_Actor_SetCombatTraceInterval
	(
	"combattraceinterval",
	EV_DEFAULT,
	"f",
	"interval",
	"Determines how often an actor will re-trace when doing can-attack types of checks"
	);

Event EV_Actor_UseWeaponDamage
   (
	"useweapondamage",
	EV_TIKIONLY,
	"SB",
	"hand setflag",
	"Makes the melee event reference the damage of the weapon in the specified hand."
	);

Event EV_Actor_StrictlyFollowPath
   (
	"strictlyfollowpath",
	EV_DEFAULT,
	"b",
	"boolean",
	"Lets the actor know if he should follow paths exactly or if he can go directly to his goal."
	);
Event EV_Actor_EvaluateEnemies
	(
	"evaluateenemies",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor evaluate his enemy list"
	);

Event EV_Actor_ForgetEnemies
	(
	"forgetenemies",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the actor forget about all enemies for one frame"
	);

Event EV_Actor_SetMaxHeadYaw
	(
	"maxheadyaw",
	EV_DEFAULT,
	"f",
	"maxyaw",
	"Sets the max yaw the headwatcher can turn the head"
	);

Event EV_Actor_SetMaxHeadPitch
	(
	"maxheadpitch",
	EV_DEFAULT,
	"f",
	"maxpitch",
	"Sets the max pitch the headwatcher can turn the head"
	);

Event EV_Actor_SetPostureStateMap
	(
	"posturestatemap",
	EV_DEFAULT,
	"sB",
	"statemap loadingFlag",
	"Sets the state machine for the posture controller" 
	);

Event EV_Actor_SendEventToGroup
	(
	"sendeventtogroup",
	EV_DEFAULT,
	"sSSSSS",
	"event parm parm parm parm parm",
	"sends the specified event to the entire group"
	);

Event EV_Actor_GroupAttack
	(
	"groupattack",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sends and attack event to the whole group with this actors current enemy"
	);

Event EV_Actor_GroupActorType
	(
	"groupactortype",
	EV_DEFAULT,
	"s",
	"actortype",
	"Sends an actortype event to the whole group"
	);

Event EV_Actor_SetMasterState
	(
	"setmasterstate",
	EV_DEFAULT,
	"s",
	"state_name",
	"Sets the master state"
	);

Event EV_Actor_PrintDebugMessage
	(
	"printmessage",
	EV_DEFAULT,
	"s",
	"message",
	"Prints a warning message to the console"
	);

Event EV_Actor_SelectNextEnemy
	(
	"SelectNextEnemy",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sets the actor's current enemy to be the next enemy in it's hate list, assuming there is one."
	);

Event EV_Actor_SelectClosestEnemy
	(
	"selectclosestenemy",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sets the actor's current enemy to be the closest enemy in it's hate list "
	);

Event EV_Actor_SetGroupDeathThread
	(
	"groupdeaththread",
	EV_DEFAULT,
	"s",
	"thread_name",
	"Sets a thread to call when all the members of a group have been killed"
	);

Event EV_Actor_SetAnimSet
	(
	"useanimset",
	EV_DEFAULT,
	"s",
	"anim_set",
	"Sets the AnimSet... Valid Set Names are AnimSet1 , AnimSet2 "
	);

Event EV_Actor_SetPostureState
	(
	"setposturestate",
	EV_DEFAULT,
	"ss",
	"currentState requestedState",
	"Sets the Posture State"
	);

Event EV_Actor_SetTalkWatchMode
	(
	"settalkwatchmode",
	EV_DEFAULT,
	"sB",
	"mode useConvAnim",
	"Sets the talk watch mode -- valid entries are turnto, headwatchonly, and ignore"
	);

Event EV_Actor_PrepareMissionFailure
	(
	"failmission",
	EV_DEFAULT,
	"fS",
	"time reason",
	"Fails the mission in the time specified"
	);

Event EV_Actor_FailMission
	(
	"domissionfailure",
	EV_DEFAULT,
	"S",
	"reason",
	"Fails the mission"
	);

Event EV_Actor_DebugEvent
	(
	"debugevent",
	EV_DEFAULT,
	NULL,
	NULL,
	"Called for Debug Purposes from state machine"
	);

Event EV_Actor_UnreserveCurrentHelperNode
	(
	"unreservecurrenthelpernode",
	EV_CODEONLY,
	NULL,
	NULL,
	"Unreserves the current helper node"
	);

Event EV_Actor_ProjectileClose
	(
	"projectileclose",
	EV_CODEONLY,
	"e",
	"owener",
	"Informs Actor that a projectile is close"
	);

Event EV_Actor_SaveOffLastHitBone
	(
	"saveofflasthitbone",
	EV_CODEONLY,
	NULL,
	NULL,
	"Saves off the last hit_bone"
	);

Event EV_Actor_ClearTorsoAnim
	(
	"cleartorsoanim",
	EV_CODEONLY,
	NULL,
	NULL,
	"clears the f'ng torso anim"
	);

Event EV_Actor_SetPlayPainSoundInterval
	(
	"setplaypainsoundinterval",
	EV_DEFAULT,
	"f",
	"interval",
	"Sets the pain sound interval"
	);

Event EV_Actor_SetContextSoundInterval
	(
	"setcontextsoundinterval",
	EV_DEFAULT,
	"f",
	"interval",
	"Sets the context sound ( dialog ) interval "
	);

Event EV_Actor_SetMinPainTime
	(
	"setminpaintime",
	EV_DEFAULT,
	"f",
	"time",
	"Sets the minimum pain time"
	);

Event EV_Actor_SetEnemyTargeted
	(
	"setenemytargeted",
	EV_DEFAULT,
	"b",
	"targeted",
	"Sets whether or not the enemy should display targeted shader"
	);

Event EV_Actor_SetActivationDelay
	(
	"setactivationdelay",
	EV_DEFAULT,
	"f",
	"delay",
	"If set up to use it, actors will delay action for the specifed delay time"
	);

Event EV_Actor_SetActivationStart
	(
	"startactivationtimer",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sets the activationStart time to the current level time"
	);

Event EV_Actor_SetCheckConeOfFireDistance
	(
	"SetCheckConeOfFireDistance",
	EV_DEFAULT,
	"f",
	"distance",
	"Sets how close an actor must be for IN_CONE_OF_FIRE checks from a state machine."
	);

Event EV_Actor_AddCustomThread
	(
	"addcustomthread",
	EV_DEFAULT,
	"ss",
	"threadType threadName",
	"Adds a custom thread to the actor.  The thread type is the specific type to call, the name is the thread to call"
	);

Event EV_Actor_SetHeadWatchMaxDistance
	(
	"setheadwatchmaxdistance",
	EV_DEFAULT,
	"f",
	"maxdistance",
	"Sets the max distance for the headwatcher"
	);

Event EV_Actor_AnimateOnce
	(
	"animateonce",
	EV_DEFAULT,
	"s",
	"anim_name",
	"Runs the specified animation one time, then holds the last frame"
	);

Event EV_Actor_SetDeathKnockbackValues
	(
	"setdeathknockbackvalues",
	EV_DEFAULT,
	"ff",
	"vertical_value horiz_value",
	"Sets Death Knockback Values"
	);

char actor_flag_strings[ ACTOR_FLAG_MAX ][ 32 ] =
   {
	"noiseheard",
	"investigating",
	"deathgib",
	"deathfade",
	"nochatter",
	"inactive",
	"animdone",
	"statedonetimevalid",
	"masterstatedonetimevalid",
	"AIon",
	"lastcanseeenemy",
	"lastcanseeenemynofov",
	"dialogplaying",
	"radiusdialogplaying",
	"allowtalk",
	"damageonceon",
	"damageoncedamaged",
	"bounceoff",
	"notifiyothersatdeath",
	"hasthing1",
	"hasthing2",
	"hasthing3",
	"hasthing4",
	"lastattackhit",
	"started",
	"allowhangback",
	"usegravity",
	"spawnfailed",
	"fadingout",
	"deathshrink",
	"deathsink",
	"staysolid",
	"stunned",
	"allowfall",
	"finished",
	"inlimbo",
	"canwalkonothers",
	"pushable",
	"lasttrytalk",	
	"targetable",
	"immortal",
	"turninghead",
	"movingeyes",
	"diecompletely",
	"bleedafterdeath",
	"ignorestuckwarning",
	"ignoreoffgroundwarning",
	"allowedtokill",
	"touchtriggers",
	"ignorewater",
	"neverignoresounds",
	"simplepathfinding",
	"havemoved",
	"nopainsounds",
	"updatebosshealth",
	"ignorepainfromactors",
	"damageallowed",
	"atcovernode",
	"waitfornewenemy",
	"takedamage",
	"usedamageskins",
	"captured",
	"turretmode",
	"incominghitscan",
	"respondingtohitscan",
	"meleehitworld",
	"torsoanimdone",
	"weaponready",
	"disabled",
	"inalcove",
   "inconeoffire",
   "inplayerconeoffire",
   "playerincallvolume",
   "incallvolume",
   "outoftorsorange",
   "ducked",
   "prone",
   "shouldblink",
   "crippled",
   "retreating",
   "hidden",
   "followinginformation",
   "displayingfailureFX",
   "groupmemberinjured",
   "canhealother",
   "strictlyfollowpath",
   "postureanimdone",
   "attackingenemy",
   "updatehatebasedonattackers",
   "lastcanseeplayer",
   "lastcanseeplayernofov",   
   "meleeallowed",
   "playingdialoganim",
   "usinghud",
   "forcelifebar",
   "updateactionlevel",
   "canchangeanim",
   "usefollowrangefornodes",
   "immediateactivate",
   "cannotdisintegrate",
   "cannotuse",
   "cannotfreeze"


   };

char actor_notify_strings[ ACTOR_FLAG_MAX ][ 32 ] =
   {
   "on_damage",
   "on_killed",
   "on_spottedenemy"
   };

CLASS_DECLARATION( Sentient, Actor, "monster_generic" )
	{
		{ &EV_Activate, 								&Actor::ActivateEvent							},
		{ &EV_Actor_BlindlyFollowPath, 					&Actor::BlindlyFollowPath						},
		{ &EV_Actor_SetSimplifiedThink, 				&Actor::SetSimplifiedThink						},
		{ &EV_Actor_SetActorToActorDamageModifier,		&Actor::SetActorToActorDamageModifier			},
		{ &EV_Use,										&Actor::UseEvent								},
		{ &EV_Actor_OnUse,								&Actor::SetOnUseThread							},
		{ &EV_Actor_NoUse,								&Actor::ClearOnUseThread						},
		{ &EV_Actor_Sleep,								&Actor::Sleep									},
		{ &EV_Actor_Wakeup, 							&Actor::Wakeup									},
		{ &EV_Actor_SetTargetType,						&Actor::SetTargetType							},
		{ &EV_Actor_Start,								&Actor::Start									},
		{ &EV_Pain, 									&Actor::Pain									},
		{ &EV_Killed,									&Actor::Killed									},
		{ &EV_Actor_Dead,								&Actor::Dead									},
		{ &EV_Actor_Suicide,							&Actor::Suicide 								},
		{ &EV_Actor_ForwardSpeed,						&Actor::ForwardSpeedEvent						},
		{ &EV_Actor_Fov,								&Actor::SetFOV									},
		{ &EV_Actor_VisionDistance, 					&Actor::SetVisionDistance						},
		{ &EV_Actor_SetEnemyType,						&Actor::SetEnemyType							},
		{ &EV_Actor_ClearCurrentEnemy,					&Actor::ClearCurrentEnemy						},
		{ &EV_Actor_Swim,								&Actor::SwimEvent								},
		{ &EV_Actor_Fly,								&Actor::FlyEvent								},
		{ &EV_Actor_NotLand,							&Actor::NotLandEvent							},
		{ &EV_Actor_SetDialogMode,						&Actor::SetDialogMode							},
		{ &EV_Actor_DialogAnimDone, 					&Actor::DialogAnimDone							},
		{ &EV_Actor_RunThread,							&Actor::RunThread								},
		{ &EV_Actor_Statemap,							&Actor::LoadStateMap							},
		{ &EV_Actor_MasterStateMap, 					&Actor::LoadMasterStateMap						},
		{ &EV_Actor_SetBehaviorPackage,                 &Actor::SetBehaviorPackage						},
		{ &EV_Actor_UseBehaviorPackage,                 &Actor::UseBehaviorPackage						},
		{ &EV_Actor_ChildUseBehaviorPackage,			&Actor::ChildUseBehaviorPackage					},
		{ &EV_Actor_ChildSetAnim,						&Actor::ChildSetAnim							},
		{ &EV_Actor_ChildSuicide,						&Actor::ChildSuicide							},
		{ &EV_Actor_IfEnemyVisible, 					&Actor::IfEnemyVisibleEvent 					},
		{ &EV_Actor_IfNear, 							&Actor::IfNearEvent								},
		{ &EV_Actor_Idle,								&Actor::GoIdle 									},
		{ &EV_Actor_LookAt, 							&Actor::LookAt 									},
		{ &EV_Actor_TurnTo, 							&Actor::TurnToEvent								},
		{ &EV_Actor_HeadWatch,							&Actor::HeadWatchEvent							},
		{ &EV_Actor_ResetHead,							&Actor::ResetHeadEvent							},
		{ &EV_Actor_EyeWatch,							&Actor::EyeWatchEvent							},
		{ &EV_Actor_ResetEye,							&Actor::ResetEyeEvent							},
		{ &EV_Actor_ResetTorso, 						&Actor::ResetTorsoEvent							},
		{ &EV_Actor_HeadAndEyeWatch,					&Actor::HeadAndEyeWatchEvent 					},
		{ &EV_Actor_EndBehavior,						&Actor::EndBehaviorEvent						},
		{ &EV_Actor_EndHeadBehavior,					&Actor::EndHeadBehaviorEvent					},
		{ &EV_Actor_EndEyeBehavior,						&Actor::EndEyeBehaviorEvent						},
		{ &EV_Actor_EndTorsoBehavior,					&Actor::EndTorsoBehaviorEvent					},
		{ &EV_Actor_NotifyBehavior, 					&Actor::NotifyBehavior 							},
		{ &EV_Actor_NotifyHeadBehavior, 				&Actor::NotifyHeadBehavior						},
		{ &EV_Actor_NotifyEyeBehavior,					&Actor::NotifyEyeBehavior						},
		{ &EV_Actor_NotifyTorsoBehavior,				&Actor::NotifyTorsoBehavior						},
		{ &EV_Actor_FallToDeath,						&Actor::FallToDeathEvent 						},
		{ &EV_Actor_WalkTo, 							&Actor::WalkTo 									},		
		{ &EV_Actor_WalkWatch,							&Actor::WalkWatch								},
		{ &EV_Actor_JumpTo, 							&Actor::JumpToEvent								},
		{ &EV_Actor_WarpTo, 							&Actor::WarpTo 									},
		{ &EV_Actor_Anim,								&Actor::Anim									},
		{ &EV_Actor_SetAnim,							&Actor::SetAnim									},
		{ &EV_Actor_Attack, 							&Actor::AttackEntity							},
		{ &EV_Actor_AttackPlayer,						&Actor::AttackPlayer 							},
		{ &EV_Actor_Remove, 							&Actor::RemoveUselessBody						},
		{ &EV_Actor_ReserveNode,						&Actor::ReserveNodeEvent						},
		{ &EV_Actor_ReleaseNode,						&Actor::ReleaseNodeEvent						},
		{ &EV_Actor_IfCanHideAt,						&Actor::IfCanHideAtEvent						},
		{ &EV_Actor_IfEnemyWithin,						&Actor::IfEnemyWithinEvent						},
		{ &EV_HeardSound,								&Actor::HeardSound								},
		{ &EV_Actor_BroadcastAlert, 					&Actor::BroadcastAlert							},
		{ &EV_Actor_Melee,								&Actor::MeleeEvent								},
		{ &EV_Actor_PainThreshold,						&Actor::SetPainThresholdEvent					},
		{ &EV_Actor_SetKillThread,						&Actor::SetKillThreadEvent						},
		{ &EV_SetHealth,								&Actor::SetHealth								},
		{ &EV_SetMaxHealth, 							&Actor::SetMaxHealth							},
		{ &EV_Actor_EyePositionOffset,					&Actor::EyeOffset								},
		{ &EV_Actor_DeathFade,							&Actor::DeathFadeEvent							},
		{ &EV_Actor_DeathEffect,						&Actor::setDeathEffect							},
		{ &EV_Actor_DeathShrink,						&Actor::DeathShrinkEvent						},
		{ &EV_Actor_DeathSink,							&Actor::DeathSinkEvent							},
		{ &EV_Actor_StaySolid,							&Actor::StaySolidEvent							},
		{ &EV_Actor_NoChatter,							&Actor::NoChatterEvent							},
		{ &EV_Actor_TurnSpeed,							&Actor::SetTurnSpeed 							},
		{ &EV_Actor_SetActorFlag,						&Actor::SetActorFlag							},
		{ &EV_Actor_SetNotifyFlag,						&Actor::SetNotifyFlag							},
		{ &EV_Actor_SetVar, 							&Actor::SetVar									},
		{ &EV_Actor_PersistData,						&Actor::SetVar									},
		{ &EV_Actor_SetVarTime,							&Actor::SetVarTime								},
		{ &EV_Actor_SetMaxInactiveTime, 				&Actor::SetMaxInactiveTime						},
		{ &EV_Anim_Done,								&Actor::AnimDone								},
		{ &EV_Torso_Anim_Done,							&Actor::TorsoAnimDone							},
		{ &EV_Actor_ProjAttack, 						&Actor::FireProjectile 							},
		{ &EV_Actor_BulletAttack,						&Actor::FireBullet								},
		{ &EV_Actor_RadiusAttack,						&Actor::FireRadiusAttack 						},
		{ &EV_Actor_Active, 							&Actor::Active 									},
		{ &EV_Actor_SpawnGib,							&Actor::SpawnGib								},
		{ &EV_Actor_SpawnGibAtTag,						&Actor::SpawnGibAtTag 							},
		{ &EV_Actor_SpawnNamedGib,						&Actor::SpawnNamedGib 							},
		{ &EV_Actor_SpawnBlood, 						&Actor::SpawnBlood								},
		{ &EV_Actor_AIOn,								&Actor::TurnAIOn								},
		{ &EV_Actor_AIOff,								&Actor::TurnAIOff 								},
		{ &EV_Actor_SetIdleThread,						&Actor::SetIdleThread 							},
		{ &EV_ActorRegisterParts,						&Actor::RegisterParts 							},
		{ &EV_ActorRegisterSelf,						&Actor::RegisterSelf							},
		{ &EV_ActorName,								&Actor::Name									},
		{ &EV_ActorPartName,							&Actor::PartName								},
		{ &EV_Actor_SendCommand,						&Actor::SendCommand								},
		{ &EV_ActorSetupTriggerField,					&Actor::SetupTriggerField 						},
		{ &EV_ActorTriggerTouched,						&Actor::TriggerTouched							}, 
		{ &EV_ActorIncomingProjectile,					&Actor::IncomingProjectile						},
		{ &EV_ActorSpawnActor,							&Actor::SpawnActorAtTag							},
		{ &EV_ActorSpawnActorAtLocation,				&Actor::SpawnActorAtLocation					},
		{ &EV_ActorSpawnActorAboveEnemy,				&Actor::SpawnActorAboveEnemy 					},
		{ &EV_Actor_AddDialog,							&Actor::AddDialog								},
		{ &EV_Actor_DialogDone, 						&Actor::DialogDone								},
		{ &EV_Actor_PlayDialog, 						&Actor::PlayDialog								},
		{ &EV_Actor_StopDialog, 						&Actor::StopDialog								},
		{ &EV_Actor_BranchDialog,						&Actor::BranchDialog							},
		{ &EV_Sentient_SetMouthAngle,					&Actor::SetMouthAngle 							},
		{ &EV_Actor_AllowTalk,							&Actor::AllowTalk								},
		{ &EV_Actor_AllowHangBack,						&Actor::AllowHangBack 							},
		{ &EV_Actor_SolidMask,							&Actor::SolidMask 								},
		{ &EV_Actor_IgnoreMonsterClip,					&Actor::IgnoreMonsterClip 						},
		{ &EV_Actor_NotSolidMask,						&Actor::NotSolidMask							},
		{ &EV_Actor_NoMask, 							&Actor::NoMask									},
		{ &EV_Actor_SetMask,							&Actor::SetMask									},
		{ &EV_Actor_PickupEnt,							&Actor::PickupEnt 								},
		{ &EV_Actor_ThrowEnt,							&Actor::ThrowEnt								},
		{ &EV_Actor_Pickup, 							&Actor::Pickup									},
		{ &EV_Actor_Throw,								&Actor::Throw 									},
		{ &EV_Actor_DamageOnceStart,					&Actor::DamageOnceStart							},
		{ &EV_Actor_DamageOnceStop, 					&Actor::DamageOnceStop 							},
		{ &EV_Actor_DamageEnemy,						&Actor::DamageEnemy								},
		{ &EV_Actor_DamageSelf, 						&Actor::DamageSelf								},
		{ &EV_Actor_TurnTowardsEnemy,					&Actor::TurnTowardsEnemy						},
		{ &EV_Actor_TurnTowardsPlayer,					&Actor::TurnTowardsPlayer						},
		{ &EV_Actor_TurnTowardsEntity,					&Actor::TurnTowardsEntity						},
		{ &EV_Actor_GotoNextStage,						&Actor::GotoNextStage 							},
		{ &EV_Actor_GotoPrevStage,						&Actor::GotoPrevStage 							},
		{ &EV_Actor_GotoStage,							&Actor::GotoStage 								},
		{ &EV_Actor_GetStage,							&Actor::GetStage 								},
		{ &EV_Actor_NotifyOthersAtDeath,				&Actor::NotifyOthersAtDeath						},
		{ &EV_Actor_SetBounceOff,						&Actor::SetBounceOff							},
		{ &EV_Actor_BounceOff,							&Actor::BounceOffEvent							},
		{ &EV_Actor_SetBounceOffEffect, 				&Actor::SetBounceOffEffect						},
		{ &EV_Actor_SetHaveThing,						&Actor::SetHaveThing							},
		{ &EV_Actor_SetUseGravity,						&Actor::SetUseGravity 							},
		{ &EV_Actor_SetAllowFall,						&Actor::SetAllowFall							},
		{ &EV_Actor_SetDeathSize,						&Actor::SetDeathSize							},
		{ &EV_Actor_Fade,								&Actor::FadeEvent 								},
		{ &EV_Stun, 									&Actor::StunEvent 								},
		{ &EV_Actor_AddSpawnItem,						&Actor::AddSpawnItem							},
		{ &EV_Actor_SetSpawnChance, 					&Actor::SetSpawnChance							},
		{ &EV_Actor_ClearSpawnItems,					&Actor::ClearSpawnItems							},
		{ &EV_Actor_SetCanBeFinishedBy, 				&Actor::SetCanBeFinishedBy						},
		{ &EV_Actor_SetFeetWidth,						&Actor::SetFeetWidth							},
		{ &EV_Actor_SetCanWalkOnOthers, 				&Actor::SetCanWalkOnOthers						},
		{ &EV_Actor_Push,								&Actor::Push									},
		{ &EV_Actor_Pushable,							&Actor::Pushable								},
		{ &EV_Actor_ChargeWater,						&Actor::ChargeWater								},
		{ &EV_Actor_SetTargetable,						&Actor::SetTargetable 							},
		{ &EV_Actor_ChangeType, 						&Actor::ChangeType								},
		{ &EV_Actor_MinimumMeleeHeight, 				&Actor::SetMinimumMeleeHeight 					},
		{ &EV_Actor_SetDamageAngles,					&Actor::SetDamageAngles							},
		{ &EV_Actor_Immortal,							&Actor::SetImmortal								},
		{ &EV_Actor_SetDieCompletely,					&Actor::SetDieCompletely						},
		{ &EV_Actor_SetBleedAfterDeath, 				&Actor::SetBleedAfterDeath						},
		{ &EV_Actor_IgnorePlacementWarning, 			&Actor::IgnorePlacementWarning					},
		{ &EV_Actor_SetIdleStateName,					&Actor::SetIdleStateName						},
		{ &EV_Actor_SetNotAllowedToKill,				&Actor::SetNotAllowedToKill						},
		{ &EV_TouchTriggers,							&Actor::TouchTriggers 							},
		{ &EV_Actor_IgnoreWater,						&Actor::IgnoreWater								},
		{ &EV_Actor_SimplePathfinding,					&Actor::SimplePathfinding 						},
		{ &EV_Actor_NoPainSounds,						&Actor::NoPainSounds							},
		{ &EV_Actor_UpdateBossHealth,					&Actor::UpdateBossHealth						},
		{ &EV_Actor_SetMaxBossHealth,					&Actor::SetMaxBossHealth						},
		{ &EV_Actor_IgnorePainFromActors,				&Actor::IgnorePainFromActors 					},
		{ &EV_Actor_DamageAllowed,						&Actor::DamageAllowed 							},
		{ &EV_Touch,									&Actor::Touched									},
		{ &EV_Actor_SetEmotion, 						&Actor::SetEmotion								},
		{ &EV_Actor_ReturnProjectile,					&Actor::ReturnProjectile 						},
		{ &EV_Actor_SetRadiusDialogRange,				&Actor::SetRadiusDialogRange 					},
		{ &EV_Actor_SetEyeAngleConstraints, 			&Actor::SetEyeAngles 							},
		{ &EV_Actor_SetActivateThread,					&Actor::SetActivateThread						},
		{ &EV_Actor_SetValidTarget, 					&Actor::SetValidTarget							},
		{ &EV_Actor_SetAlertThread, 					&Actor::SetAlertThread							},
		{ &EV_Actor_RunAlertThread, 					&Actor::RunAlertThread							},
		{ &EV_Actor_CheckActorDead, 					&Actor::checkActorDead							},
		{ &EV_Actor_EnemyActorFlag, 					&Actor::SetFlagOnEnemy							},
		{ &EV_Actor_EnemyAIOn,							&Actor::TurnOnEnemyAI							},
		{ &EV_Actor_EnemyAIOff, 						&Actor::TurnOffEnemyAI							},
		{ &EV_Actor_AttachCurrentEnemy, 				&Actor::AttachCurrentEnemy						},
		{ &EV_Actor_AttachActor,						&Actor::AttachActor								},
		{ &EV_Actor_SetEnemyAttached,					&Actor::SetEnemyAttached 						},
		{ &EV_Actor_PickUpThrowObject,					&Actor::PickupThrowObject						},
		{ &EV_Actor_TossThrowObject,					&Actor::TossThrowObject							},
		{ &EV_Actor_SetTurretMode,						&Actor::SetTurretMode							},
		{ &EV_Actor_SetHitscanResponseChance,			&Actor::SetHitscanResponse						},
		{ &EV_Actor_SetWeaponReady, 					&Actor::SetWeaponReady							},
		{ &EV_Actor_GiveActorWeapon,					&Actor::GiveActorWeapon							},
		{ &EV_Actor_RemoveActorWeapon,					&Actor::RemoveActorWeapon						},
		{ &EV_Actor_SetOnDamageThread,					&Actor::SetOnDamageThread						},
		{ &EV_Actor_SetTimeBetweenSleepChecks,			&Actor::SetTimeBetweenSleepChecks				},
		{ &EV_Actor_FollowWayPoints,					&Actor::FollowWayPoints							},
		{ &EV_Actor_SetAimLeadFactors,					&Actor::SetAimLeadFactors						},
		{ &EV_Actor_SetActorType,						&Actor::SetActorType 							},
		{ &EV_Actor_RespondTo,							&Actor::RespondTo								},
		{ &EV_Actor_PermanentlyRespondTo,				&Actor::PermanentlyRespondTo 					},
		{ &EV_Actor_RegisterBehaviorPackage,			&Actor::RegisterBehaviorPackage					},
		{ &EV_Actor_UnregisterBehaviorPackage,			&Actor::UnRegisterBehaviorPackage				},
		{ &EV_Actor_SetBehaviorPackageTendency,			&Actor::SetPackageTendency						},
		{ &EV_Actor_FuzzyEngine,						&Actor::LoadFuzzyEngine							},
		{ &EV_Actor_SetAbsoluteMaxRange,				&Actor::SetAbsoluteMax							},
		{ &EV_Actor_SetAbsoluteMinRange,				&Actor::SetAbsoluteMin							},
		{ &EV_Actor_SetPreferredMaxRange,				&Actor::SetPreferredMax							},
		{ &EV_Actor_SetPreferredMinRange,				&Actor::SetPreferredMin							},
		
		{ &EV_Actor_UseWeapon,							&Actor::UseActorWeapon							},
		{ &EV_Sentient_Attack,							&Actor::FireWeapon								},
		{ &EV_Sentient_StopFire,						&Actor::StopFireWeapon							},
		{ &EV_Actor_DebugStates,						&Actor::DebugStates								},
		{ &EV_Actor_Disable,							&Actor::SetDisabled								},
		{ &EV_Actor_Cripple,							&Actor::SetCrippled								},
		
		{ &EV_Actor_In_Alcove,							&Actor::SetInAlcove								},
		{ &EV_Actor_ResetMoveDir,						&Actor::ResetMoveDir 							},
		
		{ &EV_Actor_SetMovementMode,					&Actor::SetMovementMode							},
		{ &EV_Actor_SetHeadWatchTarget, 				&Actor::SetHeadWatchTarget						},
		{ &EV_Actor_SetHeadTwitch,		 				&Actor::setHeadTwitch							},
		{ &EV_Actor_SetFuzzyEngineActive,				&Actor::SetFuzzyEngineActive 					},
		{ &EV_Actor_SetNodeID,							&Actor::SetNodeID								},
		{ &EV_Actor_WhatAreYouDoing,					&Actor::WhatAreYouDoing							},
		{ &EV_Actor_WhatsWrong,                         &Actor::WhatsWrong								},
		
		// Personality Stuff
		{ &EV_Actor_SetAggressiveness,					&Actor::SetAggressiveness						},
		{ &EV_Actor_SetTalkiness,						&Actor::SetTalkiness 							},
		{ &EV_Actor_SetGroupNumber, 					&Actor::SetGroupNumber							},
		{ &EV_Actor_SetTendency,						&Actor::SetTendency								},
		{ &EV_Actor_SetFloatProperty,					&Actor::SetTendency								},
		
		{ &EV_Actor_Blink,								&Actor::SetBlink								},
		{ &EV_Actor_ClearArmorAdapations,				&Actor::ClearArmorAdaptions						},
		{ &EV_Actor_SetFollowTarget,					&Actor::SetFollowTarget							},
		{ &EV_Actor_SetFollowRange, 					&Actor::SetFollowRange							},
		{ &EV_Actor_SetFollowRangeMin,					&Actor::SetFollowRangeMin						},
		{ &EV_Actor_SetCombatFollowRange,				&Actor::SetFollowCombatRange					},
		{ &EV_Actor_SetCombatFollowRangeMin,			&Actor::SetFollowCombatRangeMin					},
		{ &EV_Actor_SetSteeringDirectionPreference,		&Actor::SetSteeringDirectionPreference			},
		{ &EV_Actor_SetStickToGround,					&Actor::SetStickToGround 						},
		
		{ &EV_Actor_SetDialogMorphMult, 				&Actor::setDialogMorphMult						},
		
		// Context Dialog Stuff
		{ &EV_ContextDialog_InContext,					&Actor::InContext 								},
		{ &EV_ContextDialog_IgnoreNextContext,			&Actor::SetIgnoreNextContext					},
		{ &EV_Actor_BroadcastDialog,					&Actor::BroadcastDialog							},

		{ &EV_Actor_ForceSetClip,						&Actor::ForceSetClip							},
		{ &EV_Actor_SetCombatTraceInterval,				&Actor::SetCombatTraceInterval					},
		
		{ &EV_Actor_PutawayWeapon,						&Actor::PutawayWeapon							},
		{ &EV_Actor_UseWeaponDamage,					&Actor::UseWeaponDamage							},
		{ &EV_Actor_StrictlyFollowPath,					&Actor::StrictlyFollowPath						},
		{ &EV_HelperNodeCommand,						&Actor::HelperNodeCommand						},
		{ &EV_Actor_SetMaxHeadYaw,						&Actor::SetMaxHeadYaw							},
		{ &EV_Actor_SetMaxHeadPitch,					&Actor::SetMaxHeadPitch							},
		{ &EV_Actor_SetPostureState,					&Actor::SetPostureState							},
		{ &EV_Actor_SaveOffLastHitBone,					&Actor::SaveOffLastHitBone						},
		{ &EV_Actor_SetPlayPainSoundInterval,			&Actor::SetPlayPainSoundInterval				},
		

		{ &EV_Sentient_GroupMemberInjured,				&Actor::GroupMemberInjured						},
		{ &EV_Actor_EvaluateEnemies,					&Actor::EvaluateEnemies							},
		{ &EV_Actor_ForgetEnemies,						&Actor::ForgetEnemies							},
		{ &EV_Actor_SetPostureStateMap,					&Actor::LoadPostureStateMachine					},
		{ &EV_Posture_Anim_Done,						&Actor::PostureAnimDone							},
		{ &EV_Actor_SendEventToGroup,					&Actor::SendEventToGroup						},
		{ &EV_Actor_GroupAttack,						&Actor::GroupAttack								},
		{ &EV_Actor_GroupActorType,						&Actor::GroupActorType							},
		{ &EV_Actor_SetMasterState,						&Actor::SetMasterState							},
		{ &EV_Actor_PrintDebugMessage,					&Actor::PrintDebugMessage						},
		{ &EV_ProcessGameplayData,						&Actor::processGameplayData						},
		{ &EV_Actor_SelectNextEnemy,					&Actor::SelectNextEnemy							},
		{ &EV_Actor_SelectClosestEnemy,					&Actor::SelectClosestEnemy						},
		{ &EV_Actor_SetGroupDeathThread,				&Actor::SetGroupDeathThread						},
		{ &EV_Actor_SetAnimSet,							&Actor::SetAnimSet								},
		{ &EV_Actor_SetSelfDetonateModel,				&Actor::SetSelfDetonateModel					},
		{ &EV_Actor_SetTalkWatchMode,					&Actor::SetTalkWatchMode						},
		{ &EV_Actor_PrepareMissionFailure,				&Actor::PrepareToFailMission					},
		{ &EV_Actor_FailMission,						&Actor::FailMission								},
		{ &EV_Actor_DebugEvent,							&Actor::DebugEvent								},
		{ &EV_Actor_UnreserveCurrentHelperNode,			&Actor::UnreserveCurrentHelperNode				},
		{ &EV_Actor_ProjectileClose,					&Actor::ProjectileClose							},
		{ &EV_Actor_ClearTorsoAnim,						&Actor::ClearTorsoAnim							},
		{ &EV_Actor_SetContextSoundInterval,			&Actor::SetContextInterval						},
		{ &EV_Actor_SetMinPainTime,						&Actor::SetMinPainTime							},
		{ &EV_Actor_SetEnemyTargeted,					&Actor::SetEnemyTargeted						},
		{ &EV_Actor_SetActivationDelay,					&Actor::SetActivationDelay						},
		{ &EV_Actor_SetActivationStart,					&Actor::SetActivationStart						},
		{ &EV_Actor_SetCheckConeOfFireDistance,			&Actor::SetCheckConeOfFireDistance				},
		{ &EV_Actor_AddCustomThread,					&Actor::AddCustomThread							},
		{ &EV_Actor_SetHeadWatchMaxDistance,			&Actor::SetHeadWatchMaxDistance					},
		{ &EV_Actor_AnimateOnce,						&Actor::AnimateOnce								},
		{ &EV_Actor_SetDeathKnockbackValues,			&Actor::SetDeathKnockbackValues					},

		//Game Specific Events
		{ NULL, NULL }
	};

//===================================================================================
// Construction and Destruction
//==================================================================================

//
// Name:        Actor()
// Parameters:  None
// Description: Constructor
//
Actor::Actor()
	{
	Event *immunity_event;

	forcedEnemy = NULL;

   //
   // make sure this is a modelanim entity
   //
   edict->s.eType     = ET_MODELANIM;
	edict->clipmask	 = MASK_MONSTERSOLID;
	edict->svflags		|= SVF_MONSTER;
	edict->ownerNum    = ENTITYNUM_NONE;
	

	// Set ActorType and TargetType
	actortype          = IS_ENEMY;
	targetType         = ATTACK_ANY;

	//Set SolidType and MoveType
	setSolidType( SOLID_BBOX );
	setMoveType( MOVETYPE_STEP );

	// Clear All Flags
	actor_flags1 = 0;
	actor_flags2 = 0;
	actor_flags3 = 0;
	actor_flags4 = 0;


	// Set default AnimSet
	animset = "AnimSet1";

   // Clear Notify Flags;
   notify_flags1 = 0;

	// Clear All Behaviors
	behavior      = NULL;
	headBehavior  = NULL;
	eyeBehavior   = NULL;
	torsoBehavior = NULL;
	
	// Set up Statemap
	statemap     = NULL;	
	currentState = NULL;
	globalState  = NULL;
	lastState    = NULL;
	state_time   = level.time;	
	times_done   = 0;

	masterstatemap			= NULL;
	currentMasterState		= NULL;
	lastMasterState			= NULL;
	masterstate_time		= level.time;
	masterstate_times_done	= 0;

	// Set up FuzzyEngine
	fuzzyEngine = NULL;
   fuzzyEngine_active = false;

	// Threads
	onuse_thread_name = "";
	escape_thread     = "";
	captured_thread   = "";
	activate_thread   = "";
	ondamage_thread   = "";
	alert_thread      = "";

	//Death KnockBack
	deathKnockbackVerticalValue = 300;
	deathKnockbackHorizontalValue = 500;


	// Ranges
	absoluteMin = 20.0f;
	absoluteMax = 175.0f; // Was 300
	preferredMin = 50.0f;
	preferredMax = 175.0f; // Was 375
   //preferredMax = 95.0f; // Was 375

	// Lead Factors for projectile aiming
	minLeadFactor = 0.0f;
	maxLeadFactor = 2.0f;

	//SomeDialog Defaults
	radiusDialogRange  = 125.0f;
	DialogMode         = DIALOG_MODE_NORMAL;
	dialog_list        = NULL;
	dialog_done_time   = 0;
	_ignoreNextContext = false;
	_nextContextTime = 0.0f;
	_contextInterval = 15.0f;

	saved_bone_hit = -9999;

	//Eye Angle Defaults
	minEyeYawAngle    = -30.0f;
	maxEyeYawAngle    =  30.0f;
	minEyePitchAngle  = -30.0f;
	maxEyePitchAngle  =  30.0f;

   //Group Number
   //groupnumber       = 0;

	//Do We Bleed?
   if ( com_blood->integer )
      {
      flags |= FL_BLOOD;
      flags |= FL_DIE_GIBS;
      }

   // don't talk all at once initially
	chattime      = G_Random( 20.0f );
	nextsoundtime = 0;

	// All actors start immune to falling damage
	immunity_event = new Event( EV_Sentient_AddImmunity );
	immunity_event->AddString( "falling" );
	ProcessEvent( immunity_event );
   
	// ThrowObject Stuff
	haveThrowObject = false;

	useConvAnims = true;

	// Set our default size
	setSize( Vector( "-16 -16 0" ), Vector( "16 16 116" ) );
	
	// Health
	health				             = 100;
	max_health			             = health;
	
	// General Data
	takedamage			             = DAMAGE_AIM;
	deadflag				             = DEAD_NO;
	mode                           = ACTOR_MODE_AI; //ACTOR_MODE_IDLE;
	max_inactive_time              = MAX_INACTIVE_TIME;
	newanimevent                   = NULL;
	newTorsoAnimEvent              = NULL;
	groundentity                   = NULL;
	saved_mode                     = ACTOR_MODE_NONE;
	showStates                     = DEBUG_NONE;
	talkMode						= TALK_TURNTO;

	mass					             = 200;	
	stage                          = 1;
	newanimnum                     = -1;
	newTorsoAnimNum                = -1;
	pain_threshold                 = 20;
   minimum_melee_height           = -100;
	
	air_finished                   = level.time + 5.0f;

	globalState                    = NULL;
	global_state_name              = "GLOBAL_MAIN";
		

	actorrange_time                = 0;	
   canseeenemy_time               = 0;
   canseeplayer_time               = 0;
   last_time_active               = 0;
	next_player_near               = 0;
	last_used_time                 = 0;
	bullet_hits                    = 0;
	state_flags                    = 0;
	num_of_spawns                  = 0;
	next_drown_time                = 0;	
	next_pain_time				   = 0;
	min_pain_time				   = 1.0;
	next_forced_pain_time		   = 0;
	max_pain_time				   = 2.5;

   last_jump_time                 = 0;
	spawn_chance                   = 0;
	feet_width                     = 0;
	next_find_enemy_time           = 0;	
	damage_angles                  = 0;	
	real_head_pitch                = 0;
	next_pain_sound_time           = 0;	
	max_boss_health                = 0;
	next_blink_time                = 0;
	shotsFired                     = 0;
	ondamage_threshold             = 0;
	timeBetweenSleepChecks			= 10.0f;
   currentSplineTime              = 0;
   _nextCheckForWorkNodeTime		= 0.0f;
   _nextCheckForHibernateNodeTime	= 0.0f;
   _nextCheckForEnemyPath			= 0.0f;
   _havePathToEnemy = false;
   _nextPathDistanceToFollowTargetCheck = 0.0f;

	saved_anim_event_name          = "";
	newanim                        = "";
	newTorsoAnim                   = "";
	last_anim_event_name           = "";
	last_torso_anim_event_name     = "";
	emotion                        = "none";

	hitscan_response_chance        = 0.0f;
	actor_to_actor_damage_modifier = 1.0f;
	
	gunoffset                      = Vector(0, 0, 44);	
   eyeoffset                      = Vector(0, 0, 0);
	eyeposition                    = Vector(0, 0, 64);	
	velocity                       = Vector(0, 0, -20);	
	
	incoming_bullet                = false;
	validTarget                    = true;
	haveAttached                   = false;
	
	showStates                        = DEBUG_NONE;
	_useWeaponDamage				= WEAPON_ERROR;

	_checkedChance = false;
	_dialogMorphMult = 1.0f;
   
	_nextPlayPainSoundTime = 0.0f;
	_playPainSoundInterval = 2.0f; //was 0.5

	activationDelay = 0.0f;
	activationStart = 0.0f;

   //1st playable hack
   lastPathCheck_Work = 0.0f;
   lastPathCheck_Flee = 0.0f;
   lastPathCheck_Patrol = 0.0f;
   testing = false;
	_levelAIOff		= false;

   // CurrentHelperNode
   currentHelperNode.node   = NULL;
   currentHelperNode.mask   = 0;
   currentHelperNode.nodeID = 0;

   ignoreHelperNode.node		= NULL;
   ignoreHelperNode.mask		= 0;
   ignoreHelperNode.nodeID		= 0;

   // FollowTarget
   followTarget.currentFollowTarget = NULL;
   followTarget.specifiedFollowTarget = NULL;
   followTarget.maxRangeIdle = 384.0f;
   followTarget.minRangeIdle = 256.0;
   followTarget.maxRangeCombat = 512.0f;
   followTarget.minRangeCombat = 256.0f;

	_steeringDirectionPreference = STEER_RIGHT_ALWAYS;
	//set initial move dir;
	//angles.AngleVectors( &movedir );	
	
	bounce_off_velocity = -0.5f;

	// Set all the flags
	SetActorFlag( ACTOR_FLAG_TAKE_DAMAGE,               true );
	SetActorFlag( ACTOR_FLAG_USE_DAMAGESKINS,           true );
	SetActorFlag( ACTOR_FLAG_AI_ON,                     true );
   SetActorFlag( ACTOR_FLAG_ALLOW_TALK,                true );
	SetActorFlag( ACTOR_FLAG_ALLOW_HANGBACK,            true );
	SetActorFlag( ACTOR_FLAG_LAST_ATTACK_HIT,           true );
   SetActorFlag( ACTOR_FLAG_USE_GRAVITY,               true );
	
	SetActorFlag( ACTOR_FLAG_TARGETABLE,                true );
	SetActorFlag( ACTOR_FLAG_ALLOWED_TO_KILL,           true );
	SetActorFlag( ACTOR_FLAG_DIE_COMPLETELY,            true );
	SetActorFlag( ACTOR_FLAG_BLEED_AFTER_DEATH,         true );
	SetActorFlag( ACTOR_FLAG_TOUCH_TRIGGERS,            true );
	SetActorFlag( ACTOR_FLAG_DAMAGE_ALLOWED,            true );
	SetActorFlag( ACTOR_FLAG_SHOULD_BLINK,	             true );
	SetActorFlag( ACTOR_FLAG_MELEE_ALLOWED,				true );

	SetActorFlag( ACTOR_FLAG_LAST_CANSEEENEMY,          false );
	SetActorFlag( ACTOR_FLAG_LAST_CANSEEENEMY_NOFOV,    false );
	SetActorFlag( ACTOR_FLAG_CAPTURED,                  false );
	SetActorFlag( ACTOR_FLAG_TURRET_MODE,               false );
	SetActorFlag( ACTOR_FLAG_INCOMING_HITSCAN,          false );
	SetActorFlag( ACTOR_FLAG_RESPONDING_TO_HITSCAN,     false );
	SetActorFlag( ACTOR_FLAG_MELEE_HIT_WORLD,           false );
	SetActorFlag( ACTOR_FLAG_INACTIVE,                  false );
	SetActorFlag( ACTOR_FLAG_ANIM_DONE,                 false );
	SetActorFlag( ACTOR_FLAG_STATE_DONE_TIME_VALID,     false );
	SetActorFlag( ACTOR_FLAG_MASTER_STATE_DONE_TIME_VALID , false );
	SetActorFlag( ACTOR_FLAG_NOISE_HEARD,               false );
	SetActorFlag( ACTOR_FLAG_INVESTIGATING,             false );
	SetActorFlag( ACTOR_FLAG_DIALOG_PLAYING,            false );
	SetActorFlag( ACTOR_FLAG_RADIUS_DIALOG_PLAYING,     false );
	SetActorFlag( ACTOR_FLAG_NOTIFY_OTHERS_AT_DEATH,    false );
	SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON,            false );
	SetActorFlag( ACTOR_FLAG_BOUNCE_OFF,                false );
	SetActorFlag( ACTOR_FLAG_HAS_THING1,                false );
	SetActorFlag( ACTOR_FLAG_HAS_THING2,                false );
	SetActorFlag( ACTOR_FLAG_HAS_THING3,                false );
	SetActorFlag( ACTOR_FLAG_HAS_THING4,                false );
	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED,              false );
	SetActorFlag( ACTOR_FLAG_FADING_OUT,                false );
	SetActorFlag( ACTOR_FLAG_ALLOW_FALL,                false );
	SetActorFlag( ACTOR_FLAG_STUNNED,                   false );
	SetActorFlag( ACTOR_FLAG_PUSHABLE,                  false );
	SetActorFlag( ACTOR_FLAG_WAIT_FOR_NEW_ENEMY,        false );
	SetActorFlag( ACTOR_FLAG_DEATHFADE,                 false );
	SetActorFlag( ACTOR_FLAG_DEATHSHRINK,               false );
	SetActorFlag( ACTOR_FLAG_DEATHSINK,                 false );
	SetActorFlag( ACTOR_FLAG_NOCHATTER,                 false );
	SetActorFlag( ACTOR_FLAG_STAYSOLID,                 false );
	SetActorFlag( ACTOR_FLAG_FINISHED,                  false );
	SetActorFlag( ACTOR_FLAG_IN_LIMBO,                  false );
	SetActorFlag( ACTOR_FLAG_CAN_WALK_ON_OTHERS,        false );
	SetActorFlag( ACTOR_FLAG_LAST_TRY_TALK,             false );	
	SetActorFlag( ACTOR_FLAG_IMMORTAL,                  false );
	SetActorFlag( ACTOR_FLAG_AT_COVER_NODE,             false );
	SetActorFlag( ACTOR_FLAG_TURNING_HEAD,              false );
	SetActorFlag( ACTOR_FLAG_IGNORE_STUCK_WARNING,      false );
	SetActorFlag( ACTOR_FLAG_IGNORE_OFF_GROUND_WARNING, false );
	SetActorFlag( ACTOR_FLAG_IGNORE_WATER,              false );
	SetActorFlag( ACTOR_FLAG_NEVER_IGNORE_SOUNDS,       false );
	SetActorFlag( ACTOR_FLAG_SIMPLE_PATHFINDING,        false );
	SetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS,            false );
	SetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH,        false );
	SetActorFlag( ACTOR_FLAG_IGNORE_PAIN_FROM_ACTORS,   false );
	SetActorFlag( ACTOR_FLAG_STARTED,                   false );
	SetActorFlag( ACTOR_FLAG_DEATHGIB,                  false );
	SetActorFlag( ACTOR_FLAG_WEAPON_READY,              false );
	SetActorFlag( ACTOR_FLAG_DISABLED,                  false );
   SetActorFlag( ACTOR_FLAG_CRIPPLED,                  false );
	SetActorFlag( ACTOR_FLAG_IN_ALCOVE,                 false );
   SetActorFlag( ACTOR_FLAG_IN_CONE_OF_FIRE,           false );
   SetActorFlag( ACTOR_FLAG_IN_PLAYER_CONE_OF_FIRE,		false );
   SetActorFlag( ACTOR_FLAG_PLAYER_IN_CALL_VOLUME,     false );
   SetActorFlag( ACTOR_FLAG_IN_CALL_VOLUME,            false );
   SetActorFlag( ACTOR_FLAG_OUT_OF_TORSO_RANGE,        false );
   SetActorFlag( ACTOR_FLAG_DUCKED,                    false );
   SetActorFlag( ACTOR_FLAG_PRONE,                     false );
   SetActorFlag( ACTOR_FLAG_RETREATING,                false );
   SetActorFlag( ACTOR_FLAG_HIDDEN,                    false );
   SetActorFlag( ACTOR_FLAG_FOLLOWING_IN_FORMATION,    false );
   SetActorFlag( ACTOR_FLAG_DISPLAYING_FAILURE_FX,     false );
   SetActorFlag( ACTOR_FLAG_GROUPMEMBER_INJURED,	   false );
   SetActorFlag( ACTOR_FLAG_CAN_HEAL_OTHER,			   false );
   SetActorFlag( ACTOR_FLAG_STRICTLY_FOLLOW_PATHS,	   false );
   SetActorFlag( ACTOR_FLAG_ATTACKING_ENEMY,		   false );
   SetActorFlag( ACTOR_FLAG_UPDATE_HATE_WITH_ATTACKERS,		   false );

   SetActorFlag( ACTOR_FLAG_LAST_CANSEEPLAYER,          false );
   SetActorFlag( ACTOR_FLAG_LAST_CANSEEPLAYER_NOFOV,    false );
   SetActorFlag( ACTOR_FLAG_PLAYING_DIALOG_ANIM,		false );
   SetActorFlag( ACTOR_FLAG_USING_HUD,					false );
   SetActorFlag( ACTOR_FLAG_FORCE_LIFEBAR,				false );
   SetActorFlag( ACTOR_FLAG_UPDATE_ACTION_LEVEL,		true );
   SetActorFlag( ACTOR_FLAG_CAN_CHANGE_ANIM,			true );
   SetActorFlag( ACTOR_FLAG_USE_FOLLOWRANGE_FOR_NODES,	false );
   SetActorFlag( ACTOR_FLAG_IMMEDIATE_ACTIVATE,			false );
   SetActorFlag( ACTOR_FLAG_CANNOT_USE,					false );
   SetActorFlag( ACTOR_FLAG_CANNOT_FREEZE,				false );
   

   SetNotifyFlag( NOTIFY_FLAG_DAMAGED,                 false );
   SetNotifyFlag( NOTIFY_FLAG_KILLED,                  false ); 
   SetNotifyFlag( NOTIFY_FLAG_SPOTTED_ENEMY,		   false );
   

	// Init Helper Classes
	InitThinkStrategy();
	InitGameComponent();
	InitSensoryPerception();
	InitEnemyManager();
	InitStrategos();
	InitPackageManager();
	InitMovementSubsystem();
	InitPersonality();
	InitCombatSubsystem();
   InitHeadWatcher();
   InitPostureController();

	
	// Call ShowModel
	showModel();
	
   //
	// The following is here for reference
	//
	/*
	ObjectProgram = new Program;	
	ObjectProgram->Load( "ai/test.scr" );

	program2.Load("ai/test.scr");
	CThread *gamescript = 0;

	gamescript = Director.CreateThread( "obj_main" , ObjectProgram );
	gamescript->DelayedStart( 0 );
	*/

	// Make sure our animdir and movedir are the same;	
	setAngles( angles );
	movementSubsystem->setAnimDir( orientation[0] );
	movementSubsystem->setMoveDir( orientation[0] );

	if ( !LoadingSavegame )
		PostEvent( EV_Actor_Start, EV_POSTSPAWN );
	
	}


//
// Name:        ~Actor()
// Parameters:  None
// Description: Destructor
//
Actor::~Actor()
	{
	Actor *actor;
	actor = this;
	int i;

	if ( groupcoordinator )
		groupcoordinator->RemoveEntityFromGroup( this , GetGroupID() );

	if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
	{
		StopDialog();
	}
		
   if ( SleepList.ObjectInList( actor ) )
      {
      SleepList.RemoveObject( actor );
      }

   if ( ActiveList.ObjectInList( actor ) )
      {
      ActiveList.RemoveObject( actor );
      }

   if ( TeamMateList.ObjectInList( actor ) )
      {
      TeamMateList.RemoveObject( actor );
      }
   
   for( i=stateVarList.NumObjects(); i>0; i-- )
		{
		StateVar *var = stateVarList.ObjectAt( i );
		delete var;
		}

    stateVarList.FreeObjectList();

   for ( i = threadList.NumObjects(); i > 0; i-- )
		{
		threadlist_t *threadEntry = threadList.ObjectAt( i );
		delete threadEntry;
		}

	threadList.FreeObjectList();   

	if ( behavior )
		{
		delete behavior;
		behavior = NULL;
		}

	if ( headBehavior )
		{
		delete headBehavior;
		headBehavior = NULL;
		}
	
	if ( eyeBehavior )
		{
      delete eyeBehavior;
		eyeBehavior = NULL;
		}

	if ( torsoBehavior )
		{
      delete torsoBehavior;
		torsoBehavior = NULL;
		}

	if ( thinkStrategy )
		{
		delete thinkStrategy;
		thinkStrategy = NULL;
		}
	
	if ( gameComponent )
		{
		delete gameComponent;
		gameComponent = NULL;
		}

	if ( sensoryPerception )
		{
		delete sensoryPerception;
		sensoryPerception = NULL;
		}

	if ( strategos )
		{
		delete strategos;
		strategos = NULL;
		}
	
	if ( enemyManager )
		{
		delete enemyManager;
		enemyManager = NULL;
		}

	if ( packageManager )
		{
		delete packageManager;
		packageManager = NULL;
		}

	if ( movementSubsystem )
		{
		delete movementSubsystem;
		movementSubsystem = NULL;
		}

	if ( personality )
		{
		delete personality;
		personality = NULL;
		}
	
	if ( combatSubsystem )
		{
		delete combatSubsystem;
		combatSubsystem = NULL;
		}
   
   if ( headWatcher )
      {
      delete headWatcher;
      headWatcher = NULL;
      }

	if ( postureController )
		{
		delete postureController;
		postureController = NULL;
		}

	freeConditionals( conditionals );
	freeConditionals( master_conditionals );
	freeConditionals( fuzzy_conditionals );

	FreeDialogList();
	}

//===================================================================================
// Activity Level
//===================================================================================

//
// Name:        Sleep()
// Parameters:  Event *ev
// Description: Event Interface for Sleep()
//
void Actor::Sleep( Event *ev )
   {
   Sleep();
   }


//
// Name:        Sleep()
// Parameters:  None
// Description: Puts the actor in a sleep state
//
void Actor::Sleep( void )
   {
	Actor *actor;

   // inanimate actors don't target enemies
   if ( actortype == IS_INANIMATE )
      return;

	actor = this;

   if ( !SleepList.ObjectInList( actor ) )
      SleepList.AddObject( actor );

	if ( ActiveList.ObjectInList( actor ) )
      ActiveList.RemoveObject( actor );

   enemyManager->ClearCurrentEnemy();
   turnThinkOff();
   }


//
// Name:        Wakeup
// Parameters:  Event *ev
// Description: Event interface for Wakeup()
//
void Actor::Wakeup( Event *ev )
   {
   Wakeup();
   }


//
// Name:        Wakeup()
// Parameters:  None
// Description: Puts the actor in an awake state
//
void Actor::Wakeup( void )
   {
	Actor *actor;

	// See if already awake
	if ( isThinkOn() && !LoadingSavegame )
		return;

   // inanimate actors don't target enemies
   if ( actortype == IS_INANIMATE )
      return;

	actor = this;

   if ( SleepList.ObjectInList( actor ) )
      SleepList.RemoveObject( actor );

	if ( !ActiveList.ObjectInList( actor ) )
      ActiveList.AddObject( actor );

	turnThinkOn();
	
	// here the last_time_active must be updated!  
	// otherwise, a sleeping, script-controlled entity with no sensory stimulus will immediately
	// be put back to sleep in TrySleep on the next frame!
	last_time_active = level.time;

	}


//
// Name:        Start()
// Parameters:  Event *ev
// Description: Handles some initialization of the Actor
//
void Actor::Start( Event *ev )
	{
	// Register with other parts of self if there are any
	if ( target.length() > 0 )
		PostEvent( EV_ActorRegisterSelf, FRAMETIME );

	// add them to the active list (they will be removed by sleep).
	//if ( !ActiveList.ObjectInList( ( Actor * )this ) )
	//	ActiveList.AddObject( ( Actor * )this );

	// Align our movement and anim dirs
	Vector animDir;
	angles.AngleVectors( &animDir );

	movementSubsystem->setMoveDir( animDir );
	movementSubsystem->setAnimDir( animDir );

	_dropActorToGround();

	//if ( (!behavior || ( currentBehavior == "Idle" )) && max_inactive_time > 0.0f )
	//	Sleep();	
	//else
	//	Wakeup();

	//Let's go ahead and wakeup,
	//but let's try to fall asleep immediately after so we don't burn a lot of
	//cpu waiting for our inactivetime to kick in
	Wakeup();
	enemyManager->TrySleep();
	
	SetActorFlag( ACTOR_FLAG_STARTED, true );

	// Make sure the actor is in the idle animation of it has no state machine
	if ( !statemap )
		SetAnim( "idle" );

	// Override starting health if we're using the GameplayManager
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	GameplayFormulaData fd(this);
	if ( gpm->hasObject(getArchetype()) && gpm->hasFormula("Health"))
		health = gpm->calculate("Health", fd);
	}




//===================================================================================
// Stimuli Control 
//===================================================================================
void Actor::RespondTo( Event *ev )
	{
	str stimuli = ev->GetString( 1 );
	qboolean respond = ev->GetBoolean( 2 );
		
	sensoryPerception->RespondTo( stimuli , respond );
	}

void Actor::PermanentlyRespondTo( Event *ev )
	{
	str stimuli = ev->GetString( 1 );
	qboolean respond = ev->GetBoolean( 2 );
		
	sensoryPerception->PermanentlyRespondTo( stimuli , respond );

	}



//===================================================================================
// Event Handlers -- Actions
//   -- These Events are Primarily called from state machines, inside entry or 
//      exit commands.  The Events in this section are general, and not really
//      directly related to any kind of overriding concept, like Combat or Behavior
//      management.  
//===================================================================================

//
// Name:        TurnTowardsEnemy()
// Parameters:  Event *ev
// Description: Immediately turns the actor towards its enemy
//
void Actor::TurnTowardsEnemy(	Event *ev )
	{
	float  extraYaw;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy || (currentEnemy->flags & FL_NOTARGET ))
		return;
	
	//See if we want to add any additional yaw
	if (ev->NumArgs() > 0 )
		extraYaw = ev->GetInteger( 1 );
	else
		extraYaw = 0;

	turnTowardsEntity( currentEnemy, extraYaw );
		
	}


//
// Name:        TurnTowardsPlayer()
// Parameters:  Event *ev
// Description: Immediately turns the actor towards the player
//
void Actor::TurnTowardsPlayer( Event *ev )
	{
	float  extraYaw;

	Player* player;
	player = GetPlayer(0);

	// don't target while player is not in the game or he's in notarget
	if( !player || ( player->flags & FL_NOTARGET ) )
		return;

	//See if we want to add any additional yaw
	if (ev->NumArgs() > 0 )
		extraYaw = ev->GetInteger( 1 );
	else
		extraYaw = 0;

	turnTowardsEntity( player, extraYaw );
	}


void Actor::TurnTowardsEntity( Event *ev )
	{
	/*
	float  extraYaw;

	Entity *ent;
	ent = ev->GetEntity( 1 );

	if ( !ent )
		return;

	if (ev->NumArgs() > 1 )
		extraYaw = ev->GetInteger( 2 );
	else
		extraYaw = 0;


	turnTowardsEntity( ent, extraYaw );
	*/
	TurnTo *turnTo;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_TurnTo );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	turnTo = new TurnTo;
	turnTo->SetTarget ( ev->GetEntity( 1 ) );

	SetBehavior( turnTo, NULL, ev->GetThread() );
	

	}

//
// Name:        GoIdle()
// Parameters:  Event *ev
// Description: Forces the Actor into Idle State and Idle Mode
//
void Actor::GoIdle (	Event *ev )
	{
	const char *state_name;

	if ( !ModeAllowed( ACTOR_MODE_IDLE ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_Idle );
		return;
		}

	if ( ev->NumArgs() > 0 )
		state_name = ev->GetString( 1 );
	else
		state_name = idle_state_name;

	SetState( state_name );

	StartMode( ACTOR_MODE_IDLE );
	}



//===================================================================================
// Event Handlers -- Script Commands
//   -- These events are Primarily called from scripts, and are not often called
//      from within a statemachine
//===================================================================================

//
// Name:        LookAt
// Parameters:  Event *ev
// Description: Sets the behavior to TurnTo
//
void Actor::LookAt( Event *ev	)
	{
	Entity *ent;
	TurnTo *turnTo;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_LookAt );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	ent = ev->GetEntity( 1 );
	if ( ent && ( ent != world ) )
		{
		turnTo = new TurnTo;
		turnTo->SetTarget( ent );
		SetBehavior( turnTo, NULL, ev->GetThread() );
		}
	}


//
// Name:        TurnToEvent
// Parameters:  Event *ev
// Description: Turns the Actor in a specified direction
//
void Actor::TurnToEvent( Event *ev	)
	{
	TurnTo *turnTo;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_TurnTo );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	turnTo = new TurnTo;
	turnTo->SetDirection( ev->GetFloat( 1 ) );

	if ( ev->NumArgs() > 1 )
		turnTo->useAnims( ev->GetBoolean( 2 ) );

	SetBehavior( turnTo, NULL, ev->GetThread() );
	}


//
// Name:        HeadAndEyeWatchEvent()
// Parameters:  Event *ev
// Description: Sets the Actor to Head and Eye Watch the 
//              Specified Entity
//
void Actor::HeadAndEyeWatchEvent( Event *ev )
	{
	Event *event;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_HeadWatch );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	event = new Event( EV_Behavior_Args );
	event->AddEntity( ev->GetEntity( 1 ) );

	if ( ev->NumArgs() > 1 )
		event->AddFloat( ev->GetFloat( 2 ) );

	SetHeadBehavior( new HeadAndEyeWatch, event, ev->GetThread() );
	}


//
// Name:        HeadWatchEvent()
// Parameters:  Event *ev
// Description: Sets the Actor to Head Watch the 
//              Specified Entity
//
void Actor::HeadWatchEvent ( Event *ev	)
	{
	//Event *event;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_HeadWatch );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	/*event = new Event( EV_Behavior_Args );
	event->AddEntity( ev->GetEntity( 1 ) );

	if ( ev->NumArgs() > 1 )
		event->AddFloat( ev->GetFloat( 2 ) );
	*/

	Entity* entToWatch;
	entToWatch = ev->GetEntity( 1 );

	if ( !entToWatch ) return;

	headWatcher->SetWatchTarget( entToWatch );
	if ( ev->NumArgs() > 1 )
		headWatcher->SetWatchSpeed( ev->GetFloat(2) );

	//SetHeadBehavior( new HeadWatch, event, ev->GetThread() );
	}


//
// Name:        ResetHeadEvent
// Parameters:  Event *ev
// Description: Resets the head
//
void Actor::ResetHeadEvent ( Event *ev	)
	{
	//Event *event;
	
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_ResetHead );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	/*
	event = new Event( EV_Behavior_Args );
	event->AddEntity( NULL );

	if ( ev->NumArgs() > 0 )
		event->AddFloat( ev->GetFloat( 1 ) );
	*/

	headWatcher->SetWatchTarget( NULL );
	//SetHeadBehavior( new HeadWatch, event, ev->GetThread() );
	}


//
// Name:        EyeWatchEvent()
// Parameters:  Event *ev
// Description: Sets the actor to Eye Watch
//              The Specified Entity
//
void Actor::EyeWatchEvent ( Event *ev )
	{
	Event *event;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_EyeWatch );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	event = new Event( EV_Behavior_Args );
	event->AddEntity( ev->GetEntity( 1 ) );

	if ( ev->NumArgs() > 1 )
		event->AddFloat( ev->GetFloat( 2 ) );

	SetEyeBehavior( new EyeWatch, event, ev->GetThread() );
	}


//
// Name:        ResetEyeEvent()
// Parameters:  Event *ev
// Description: Resets the eyes
//
void Actor::ResetEyeEvent(	Event *ev )
	{
	Event *event;
	
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_ResetEye );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	event = new Event( EV_Behavior_Args );
	event->AddEntity( NULL );

	if ( ev->NumArgs() > 0 )
		event->AddFloat( ev->GetFloat( 1 ) );

	SetEyeBehavior( new EyeWatch, event, ev->GetThread() );
	}


//
// Name:        ResetTorsoEvent()
// Parameters:  Event *ev
// Description: Resets the torso
//
void Actor::ResetTorsoEvent( Event *ev	)
	{
	/*
   Event *event;
	
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_ResetTorso );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	event = new Event( EV_Behavior_Args );
	event->AddEntity( NULL );

	event->AddInteger( 0 );
	event->AddInteger( 30 );
	event->AddInteger( 0 );

	SetEyeBehavior( new TorsoTurn, event, ev->GetThread() );	
   */

   SetControllerTag( ACTOR_TORSO_TAG, gi.Tag_NumForName( edict->s.modelindex, "Bip01 Spine1" ) );
   SetControllerAngles( ACTOR_TORSO_TAG, vec_zero );
	}


//
// Name:        FallToDeathEvent()
// Parameters:  Event *ev
// Description: Allows the Actor to play a sequence of animations
//              So that it will fall from a position and die on
//              impact
//
void Actor::FallToDeathEvent(	Event *ev )
	{
	Event *e;
	
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_FallToDeath );
		else if ( mode == ACTOR_MODE_AI )
		   SendMoveDone( ev->GetThread() );
		return;
		}
	
	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}
	
	e->AddFloat( ev->GetFloat( 1 ) );
	e->AddFloat( ev->GetFloat( 2 ) );
	e->AddFloat( ev->GetFloat( 3 ) );
	e->AddString( ev->GetString( 4 ) );
	e->AddString( ev->GetString( 5 ) );
	e->AddString( ev->GetString( 6 ) );
	if (ev->NumArgs() > 6 )
		e->AddFloat( ev->GetFloat( 7 ) );

   SetBehavior( new FallToDeath, e, ev->GetThread() );
	
	}

//
// Name:        WalkTo()
// Parameters:  Event *ev
// Description: Makes an Actor WalkTo a location
//
void Actor::WalkTo (	Event *ev )
	{
	Event *e;
	//HelperNode *node;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_WalkTo );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	if ( ev->NumArgs() > 1 )
		e->AddString( ev->GetString( 2 ) );
	else
		e->AddString( "walk" );


	if ( ev->NumArgs() > 0 )
		{
		//If we have a helper node, let's use its origin
		//node = HelperNode::FindClosestHelperNode( *this , ev->GetString( 1 ) );	
		//if ( node )
		//	e->AddVector( node->origin );
		//else
			e->AddToken( ev->GetToken( 1 ) );
		}

	if ( ev->NumArgs() > 2 )
		{
		e->AddInteger( 0 );
		e->AddInteger( ev->GetInteger( 3 ) );
		}

	if ( ev->NumArgs() > 3 )
		{
		e->AddInteger( ev->GetInteger( 4 ) );
		}

	//SetBehavior( new GotoPathNode, e, ev->GetThread() );
	SetBehavior( new GotoSpecified, e, ev->GetThread() );
	}
//
// Name:        BlindlyFollowPath()
// Parameters:  Event *ev
// Description: Makes an Actor blindly follow a helper node path
//
void Actor::BlindlyFollowPath ( Event *ev )
{
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
	{
		if ( mode == ACTOR_MODE_TALK )
		{
			RepostEvent( ev, EV_Actor_BlindlyFollowPath );
		}
		else if ( mode == ACTOR_MODE_AI )
		{
			SendMoveDone( ev->GetThread() );
		}
		return;
	}
	
	StartMode( ACTOR_MODE_SCRIPT );
	
	Event *e = new Event( EV_Behavior_Args );
	
	e->SetSource( ev->GetSource() );
	
	if ( ev->GetSource() == EV_FROM_SCRIPT )
	{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
	}
	
	if ( ev->NumArgs() > 0 )
	{
		e->AddString( ev->GetString( 1 ) );
	}
	else
	{
		e->AddString( "walk" );
	}
	
	if ( ev->NumArgs() > 1 )
	{
		e->AddFloat( ev->GetFloat( 2 ) );
	}
	
	if ( ev->NumArgs() > 2 )
	{
		e->AddString( ev->GetString( 3 ) );
	}
	
	SetBehavior( new FollowPathBlindly(), e, ev->GetThread() );
}



//
// Name:        FollowWayPoints()
// Parameters:  Event *ev
// Description: Makes an Actor Follow a Waypoint Chain
//
void Actor::FollowWayPoints (	Event *ev )
	{
	Event *e;


	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_WalkTo );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}
	
	//PathName
	e->AddString( ev->GetString( 1 ) );
	
	//Animation
	if ( ev->NumArgs() > 1 )
		e->AddString( ev->GetString( 2 ) );
	else
		e->AddString( "walk" );
	
	//StartPoint
	if ( ev->NumArgs() > 2 )
      e->AddString( ev->GetString( 3 ) );	

	SetBehavior( new GotoWayPoint, e, ev->GetThread() );
	}


//
// Name:        WalkWatch
// Parameters:  Event *ev
// Description: Makes an Actor walk to a specified location while
//              watching a Specified Entity
//
void Actor::WalkWatch (	Event *ev )
	{
	Event *e;


	if ( ev->NumArgs() < 2 )
		return;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_WalkWatch );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	// Get animation name

	if ( ev->NumArgs() > 2 )
		e->AddString( ev->GetString( 3 ) );
	else
		e->AddString( "walk" );

	// Get the node to walk to

	e->AddToken( ev->GetToken( 1 ) );

	// Get the entity to watch

	e->AddEntity( ev->GetEntity( 2 ) );

	SetBehavior( new GotoPathNode, e, ev->GetThread() );
	}

//
// Name:        WarpTo()
// Parameters:  Event *ev
// Description: Makes an actor warp to a specified location
//
void Actor::WarpTo ( Event *ev )
	{
	PathNode *goal_node;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_WarpTo );
		return;
		}

	if ( ev->NumArgs() > 0 )
		{
		goal_node = thePathManager.FindNode( ev->GetString( 1 ) );

		if ( goal_node )
			{
			origin = goal_node->origin;
			setOrigin( origin );

			angles = goal_node->angles;
			setAngles( angles );

			NoLerpThisFrame();
			}
		else
			{
			gi.WDPrintf( "Warpto failed : couldn't find goal node %s\n", ev->GetString( 1 ) );
			}
		}
	}


//
// Name:        PickupEnt()
// Parameters:  Event *ev
// Description: Makes the Actor Pickup the specified entity
//
void Actor::PickupEnt( Event *ev	)
	{
	Event *e;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_PickupEnt );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	e->AddEntity( ev->GetEntity( 1 ) );
	e->AddString( ev->GetString( 2 ) );

	SetBehavior( new PickupEntity, e, ev->GetThread() );
	}


//
// Name:        ThrowEnt()
// Parameters:  Event *ev
// Description: Makes the actor throw the specified entity
//
void Actor::ThrowEnt( Event *ev )
	{
	Event *e;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_ThrowEnt );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	e->AddString( ev->GetString( 1 ) );

	SetBehavior( new ThrowEntity, e, ev->GetThread() );
	}


//
// Name:        AttackEntity()
// Parameters:  Event *ev
// Description: Makes the actor attack the specified entity
//
void Actor::AttackEntity( Event *ev	)
	{
	Entity *target = ev->GetEntity( 1 );

	bool forceEnemy = true;

	if ( !GetActorFlag( ACTOR_FLAG_STARTED ) )
		{
		PostEvent( *ev, FRAMETIME );
		return;
		}

	if ( ev->NumArgs() > 1 )
		forceEnemy = ev->GetBoolean( 2 );

	if ( forceEnemy )
		forcedEnemy = target;


	if ( forceEnemy )
		{
		enemyManager->SetCurrentEnemy( target );
		enemyManager->LockOnCurrentEnemy( true );
		return;
		}

	sensoryPerception->Stimuli( STIMULI_SIGHT, target );
				
	if ( enemyManager->IsInHateList( target ) )
		{
		enemyManager->SetCurrentEnemy( target );
		}
	}


//
// Name:        AttackPlayer()
// Parameters:  Event *ev
// Description: Makes the Actor attack the Player
//
void Actor::AttackPlayer( Event *ev	)
	{
	if ( !GetActorFlag( ACTOR_FLAG_STARTED ) )
		{
		PostEvent( *ev, FRAMETIME );
		return;
		}


   int i;
   gentity_t *ent;

   for( i = 0; i < maxclients->integer; i++ )
		{
      ent = &g_entities[ i ];
		if ( !ent->inuse || !ent->client || !ent->entity )
			{
			continue;
			}
		
      strategos->Attack( ent->entity );
		}
	}


//
// Name:        JumpToEvent()
// Parameters:  Event *ev
// Description: Makes the Actor Jump to a specified location
//
void Actor::JumpToEvent( Event *ev )
	{
	Event *e;
	int i;
	int n;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			PostEvent( *ev, FRAMETIME );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	n = ev->NumArgs();

	for( i = 1; i <= n; i++ )
		{
		e->AddToken( ev->GetToken( i ) );
		}

	SetBehavior( new JumpToPathNode, e, ev->GetThread() );
	}


//
// Name:        RepostEvent()
// Parameters:  Event *ev,
//              Event &event_type
// Description: Reposts the passed in event
//
void Actor::RepostEvent( Event *ev,	const Event &event_type )
	{
	Event *event;
	int i;
	str token;

	event = new Event( event_type );

	for( i = 1 ; i <= ev->NumArgs() ; i++ )
		{
		token = ev->GetString( i );
		event->AddString( token.c_str() );
		}

	event->SetThread( ev->GetThread() );

	PostEvent( event, FRAMETIME );
	}


//===================================================================================
// Event Handlers -- Data Manipulation
//   -- These Events are meant to set data the actor uses, such as TargetType or 
//      EyeHeight.  These events are called from script, statemachines, and sometimes
//      from code.  Right now there are too many events in this section.  Much like
//      the Actions section above, the events here should be general and not part
//      of an overriding concept.  As I continue to refine, I will be working toward
//      that.
//===================================================================================

//
// Name:        SetMinimumMeleeHeight()
// Parameters:  Event *ev
// Description: Sets minimum_melee_height
//
void Actor::SetMinimumMeleeHeight ( Event *ev )
   {
	minimum_melee_height = ev->GetFloat( 1 );
	}


//
// Name:        SetDamageAngles()
// Parameters:  Event *ev
// Description: Sets damage_angles
//
void Actor::SetDamageAngles ( Event *ev )
   {
	damage_angles = ev->GetFloat( 1 );
	}


//
// Name:        SetImmortal()
// Parameters:  Event *ev
// Description: Sets the ACTOR_FLAG_IMMORTAL
//
void Actor::SetImmortal ( Event *ev )
   {
	qboolean isImmortal = true;

	if ( ev->NumArgs() > 0 )
		isImmortal = ev->GetBoolean( 1 );
	
	SetActorFlag( ACTOR_FLAG_IMMORTAL, isImmortal );
	}


//
// Name:        SetTargetType()
// Parameters:  Event *ev
// Description: Sets targetType -- Needs to be removed
//
void Actor::SetTargetType ( Event *ev )
	{
	targetType = (targetType_t)ev->GetInteger( 1 );
	}


//
// Name:        SetEyeAngles()
// Parameters:  Event *ev
// Description: Sets the eyeangles;
//
void Actor::SetEyeAngles (	Event *ev )

	{
	minEyeYawAngle = ev->GetFloat( 1 );
	maxEyeYawAngle = ev->GetFloat( 2 );
	minEyePitchAngle = ev->GetFloat( 3 );
	maxEyePitchAngle = ev->GetFloat( 4 );

	if ( minEyeYawAngle < -180.0f ) minEyeYawAngle = -180.0f;
	if ( maxEyeYawAngle >  180.0f ) maxEyeYawAngle = 180.0f;
	if ( minEyePitchAngle < -180.0f ) minEyePitchAngle = -180.0f;
	if ( maxEyePitchAngle >  180.0f ) maxEyePitchAngle = 180.0f;
	}


//
// Name:        SetTakeDamage()
// Parameters:  Event *ev
// Description: Sets the ACTOR_FLAG_TAKE_DAMAGE
//
void Actor::SetTakeDamage ( Event *ev )
	{
	qboolean damage = true;

	if ( ev->NumArgs() > 0 )
		damage = ev->GetBoolean( 1 );

	SetActorFlag( ACTOR_FLAG_TAKE_DAMAGE, damage );
	}


//
// Name:        SetIdleStateName()
// Parameters:  Event *ev
// Description: Sets the idle_state_name
//
void Actor::SetIdleStateName ( Event *ev )
	{
	idle_state_name = ev->GetString( 1 );
	}


//
// Name:        SetActivateThread()
// Parameters:  Event *ev
// Description: Sets the activate_thread
//
void Actor::SetActivateThread ( Event *ev	)
	{
   activate_thread = ev->GetString( 1 );
	}


//
// Name:        SetValidTarget()
// Parameters:  Event *ev
// Description: Sets validTarget Boolean -- Needs to go away, I believe
//              We should find a better way to do this
//
void Actor::SetValidTarget ( Event *ev )
	{
   Event *flagEvent;
   qboolean valid;
   
   valid = ev->GetBoolean( 1 );

   flagEvent = new Event(EV_EntityFlags);

   if( valid )
      flagEvent->AddString( "-notarget" );
   else
      flagEvent->AddString( "+notarget" );

   ProcessEvent(flagEvent);
   
	}


//
// Name:        SetAlertThread()
// Parameters:  Event *ev
// Description: Sets the alert_thread
//
void Actor::SetAlertThread ( Event *ev	)
	{
	alert_thread = ev->GetString( 1 );
	}


//
// Name:        SetEnemyType()
// Parameters:  Event *ev
// Description: Sets our enemytype
//
void Actor::SetEnemyType (	Event *ev )
	{
	enemytype = ev->GetString( 1 );
	}


//
// Name:        SetWeaponReady()
// Parameters:  Event *ev
// Description: Sets the ACTOR_FLAG_WEAPON_READY
//
void Actor::SetWeaponReady ( Event *ev	)
	{
	SetActorFlag( ACTOR_FLAG_WEAPON_READY , ev->GetBoolean( 1 ) );
	}



//===================================================================================
// StateMachine And FuzzyEngine Functions
//   -- These Functions deal with managing the Actor's State Machine
//      and Fuzzy Engine
//===================================================================================

//
// Name:        LoadStateMap()
// Parameters:  Event *ev
// Description: Loads a StateMap into memory
//
void Actor::LoadStateMap( Event *ev	)
	{
	str anim_name;
	qboolean loading;
	qboolean packageChange;

	// Load the new state map

	statemap_name = ev->GetString( 1 );

	freeConditionals( conditionals );
	//conditionals.FreeObjectList();
	statemap = GetStatemap( statemap_name, ( Condition<Class> * )Conditions, &conditionals, false );

	// Check if we're changing behavior packages
	packageChange = false;
	if ( ev->NumArgs() > 3 )
		{
		packageChange = ev->GetBoolean( 4 );
		}


	// Set the first state
	if ( ev->NumArgs() > 1 )
		idle_state_name = ev->GetString( 2 );
	else if ( fuzzyEngine )
		idle_state_name = "START";
	else
		idle_state_name = "IDLE";

	if ( ev->NumArgs() > 2 )
		loading = ev->GetBoolean( 3 );
	else
		loading = false;

	// Initialize the actors first animation

	if ( !loading )
		{
		SetState( idle_state_name.c_str() );
		SetGlobalState(global_state_name.c_str() );

		if ( currentState )
			anim_name = currentState->getLegAnim( *this, &conditionals );

		if ( anim_name == "" && !newanim.length() )
			anim_name = "idle";
			

		SetAnim( anim_name.c_str(), EV_Anim_Done );
		ChangeAnim();

		}
	}


//--------------------------------------------------------------
// Name:		LoadMasterStateMap()
// Class:		Actor
//
// Description:	Loads the Master State Map for the Actor
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::LoadMasterStateMap( Event *ev	)
	{
	qboolean loading;	

	// Load the new state map
	masterstatemap_name = ev->GetString( 1 );

	freeConditionals( master_conditionals );
	masterstatemap = GetStatemap( masterstatemap_name, ( Condition<Class> * )Conditions, &master_conditionals, false );
	
	// Set the first state
	master_idle_state_name = "START";
	
	if ( ev->NumArgs() > 2 )
		loading = ev->GetBoolean( 3 );
	else
		loading = false;

	// Initialize the actors first animation

	if ( !loading )
		{
		SetMasterState( master_idle_state_name.c_str() );		
		}
	}

//
// Name:        SetGlobalState()
// Parameters:  const char *state_name
// Description: Sets the Current Global State to state_name
//
void Actor::SetGlobalState( const char *state_name )
	{
	if ( !statemap )
		return;

	if ( deadflag )
		return;

	if ( globalState )
		globalState->ProcessExitCommands( this );

   globalState = statemap->FindGlobalState( state_name );
	}


//
// Name:        SetState()
// Parameters:  const char *state_name
// Description: Sets the Current State to state_name
//
void Actor::SetState( const char *state_name )
	{
	ClassDef *cls;
	int i;
	Event *e;

	if ( !statemap )
		return;

	if ( deadflag )
		return;

	if ( currentState )
		currentState->ProcessExitCommands( this );

   currentState = statemap->FindState( state_name );
	state_time = level.time;

	// Set the behavior

	if ( currentState  )
		{
		cls = getClass( currentState->getBehaviorName() );

		if ( cls )
			{
			if ( currentState->numBehaviorParms() )
				{
				e = new Event( EV_Behavior_Args );

				for ( i = 1 ; i <= currentState->numBehaviorParms() ; i++ )
					e->AddString( currentState->getBehaviorParm( i ) );

				SetBehavior( ( Behavior * )cls->newInstance(), e );
				}
			else
				{
				SetBehavior( ( Behavior * )cls->newInstance() );
				}
			}
		
		cls = getClass( currentState->getHeadBehaviorName() );

		if ( cls )
			{
			if ( currentState->numHeadBehaviorParms() )
				{
				e = new Event( EV_Behavior_Args );

				for ( i = 1; i <= currentState->numHeadBehaviorParms() ; i++ )
					e->AddString( currentState->getHeadBehaviorParm( i ) );

				SetHeadBehavior( ( Behavior * )cls->newInstance(), e );
				}
			else
				{
				SetHeadBehavior( ( Behavior * )cls->newInstance() );
				}
			}
		
		cls = getClass( currentState->getEyeBehaviorName() );

		if ( cls )
			{
			if ( currentState->numEyeBehaviorParms() )
				{
				e = new Event ( EV_Behavior_Args );

				for ( i = 1; i <= currentState->numEyeBehaviorParms() ; i++ )
					e->AddString( currentState->getEyeBehaviorParm( i ) );

				SetEyeBehavior( ( Behavior * )cls->newInstance(), e );
				}
			else
				{
				SetEyeBehavior( ( Behavior * )cls->newInstance() );
				}
			}

		cls = getClass( currentState->getTorsoBehaviorName() );

		if ( cls )
			{
			if ( currentState->numTorsoBehaviorParms() )
				{
				e = new Event ( EV_Behavior_Args );

				for ( i = 1; i <= currentState->numTorsoBehaviorParms(); i++ )
					e->AddString( currentState->getTorsoBehaviorParm( i ) );

				SetTorsoBehavior( (Behavior *)cls->newInstance(), e );
				}
			else
				{
				SetTorsoBehavior( (Behavior *)cls->newInstance() );
				}
			}

		InitState();
		currentState->ProcessEntryCommands( this );
		}
	else
		{
		gi.WDPrintf( "State %s not found\n", state_name );
		}
	}

void Actor::resetStateMachine( void )
{
	SetState( idle_state_name );
}


void Actor::SetMasterState( Event *ev )
{
	SetMasterState(ev->GetString( 1 ) );
}

//--------------------------------------------------------------
// Name:		SetMasterState()
// Class:		Actor
//
// Description:	Sets the Current Master State to state_name
//
// Parameters:	const str &state_name
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetMasterState( const str &state_name )
	{
	if ( !masterstatemap )
		return;

	if ( deadflag )
		return;

	if ( currentMasterState )
		currentMasterState->ProcessExitCommands( this );

	currentMasterState = masterstatemap->FindState( state_name );
	masterstate_time = level.time;
	
	// Masterstates don't have behaviors -- They are for transitioning
	// the regular statemaps that DO have behaviors.
	// Set the behavior
	if ( currentMasterState  )
		{
		InitMasterState();
		currentMasterState->ProcessEntryCommands( this );
		}
	else
		{
		gi.WDPrintf( "Master State %s not found\n", state_name.c_str() );
		}
	}

//
// Name:        InitState()
// Parameters:  None
// Description: Initializes a state
//
void Actor::InitState( void )
	{
	float min_time;
	float max_time;

	if ( !currentState )
		return;

	min_time = currentState->getMinTime();
	max_time = currentState->getMaxTime();

	if ( ( min_time != -1.0f ) && ( max_time != -1.0f ) )
		{
		SetActorFlag( ACTOR_FLAG_STATE_DONE_TIME_VALID, true );

		state_done_time = level.time + min_time + G_Random( max_time - min_time );
		}
	else
		{
		SetActorFlag( ACTOR_FLAG_STATE_DONE_TIME_VALID, false );
		}

	state_time = level.time;
	times_done = 0;

	ClearStateFlags();	
	command = "";

	SetActorFlag( ACTOR_FLAG_ANIM_DONE, false );
	SetActorFlag( ACTOR_FLAG_NOISE_HEARD, false );


	}


//--------------------------------------------------------------
// Name:		InitMasterState()
// Class:		Actor
//
// Description:	Initializes a master state
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::InitMasterState( void )
	{
	float min_time;
	float max_time;

	if ( !currentMasterState )
		return;

	min_time = currentMasterState->getMinTime();
	max_time = currentMasterState->getMaxTime();

	if ( ( min_time != -1.0f ) && ( max_time != -1.0f ) )
		{
		SetActorFlag( ACTOR_FLAG_MASTER_STATE_DONE_TIME_VALID, true );

		masterstate_done_time = level.time + min_time + G_Random( max_time - min_time );
		}
	else
		{
		SetActorFlag( ACTOR_FLAG_MASTER_STATE_DONE_TIME_VALID, false );
		}

	masterstate_time = level.time;
	masterstate_times_done = 0;	
	}

//
// Name:        RegisterBehaviorPackage()
// Parameters:  Event *ev
// Description: Registers a BehaviorPackage with the packageManager
//
void Actor::RegisterBehaviorPackage( Event *ev )
	{
	packageManager->RegisterPackage(ev->GetString( 1 ) );
	}


//
// Name:        UnRegisterBehaviorPackage()
// Parameters:  Event *ev
// Description: UnRegisters a BehaviorPackage with the packageManager
//
void Actor::UnRegisterBehaviorPackage( Event *ev )
	{
   packageManager->UnregisterPackage(ev->GetString( 1 ) );
	}


void Actor::SetPackageTendency( Event *ev )
   {
   str packageName = ev->GetString( 1 );
   float tendency  = ev->GetFloat( 2 );

   personality->SetBehaviorTendency( packageName, tendency );
   }

//
// Name:        LoadFuzzyEngine()
// Parameters:  Event *ev
// Description: Loads a Fuzzy Engine into memory
//
void Actor::LoadFuzzyEngine( Event *ev	)
	{
	// Load the new fuzzy engine

	fuzzyengine_name = ev->GetString( 1 );
   //fuzzy_conditionals.FreeObjectList();
	freeConditionals( fuzzy_conditionals );
	fuzzyEngine = GetFuzzyEngine( fuzzyengine_name, ( Condition<Class> * )Conditions, &fuzzy_conditionals, false );
   fuzzyEngine_active = true;

	}


//--------------------------------------------------------------
// Name:		ProcessActorStateMachine()
// Class:		Actor
//
// Description:	Evaluates our state map file
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ProcessActorStateMachine( void )
{
	int count;
	str behavior_arg;
	str behavior_name;
	str headBehavior_name;
	str eyeBehavior_name;
	str torsoBehavior_name;
	str currentTorsoAnim;
	str currentanim;
	str stateLegAnim;
	str stateTorsoAnim;
	ClassDef *cls = NULL;
	State *laststate = NULL;

	stateLegAnim = animname;
	stateTorsoAnim = TorsoAnimName;

	count = 0;

	if ( deadflag || !currentState )
		return;

	if ( ( mode != ACTOR_MODE_AI ) && ( mode != ACTOR_MODE_IDLE ) )
		return;
	
	do
		{
		// Since we could get into an infinite loop here, do a check to make sure we don't.
		count++;
		if ( count > 10 )
			{
			gi.WDPrintf( "Possible infinite loop in state '%s'\n", currentState->getName() );
			if ( count > 50 )
				{
				gi.Error( ERR_DROP, "Stopping due to possible infinite state loop\n" );
				break;
				}
			}

		// Determine the next state to go to
		laststate = currentState;


		//Attempt to evaluate our global state.
		if ( !currentState->IgnoreGlobalStates() && globalState )
			{
			currentState = globalState->Evaluate( *this , &conditionals );

			//If, after the evaluation, our state is still the global state, 
			//that means nothing in the global state required a transition, 
			//so we can safely evaluate our main state
			if ( currentState == globalState )
				{
				currentState = laststate;
				}
			else
				{
				ClearStateFlags();

				// Process exit commands of the last state
				laststate->ProcessExitCommands( this );
				// Process entry commands of the new state
				currentState->ProcessEntryCommands( this );
				}
			}
		
		//Evaluate our current state
		currentState = currentState->Evaluate( *this, &conditionals );

		if ( !currentState )
			return;

		// Change the behavior if the state has changed
		if ( laststate != currentState )
			{
			// Clear our _checkedChance flag
			_checkedChance = false;

			// Process exit commands of the last state
			laststate->ProcessExitCommands( this );
			lastState = laststate;

			// Process entry commands of the new state
			currentState->ProcessEntryCommands( this );


			// End Old Behaviors
			if ( behavior )
				{
				EndBehavior();
				//behavior->End(*this);
				//behavior = NULL;
				}

			if ( torsoBehavior )
			   {
				EndTorsoBehavior();
				//torsoBehavior->End(*this);
				//torsoBehavior = NULL;
			   }

			// Setup the new behavior
			behavior_name = currentState->getBehaviorName();
			
			// Check if our behavior is set up in the GPD
			if ( !behavior_name.length() )
				{
				GameplayManager *gpm = GameplayManager::getTheGameplayManager();
				str stateName = currentState->getName();
				str objname = getArchetype();

				stateName = objname + "." + stateName;
				if ( gpm->hasObject( stateName ) )
					{
					if ( gpm->hasProperty( stateName , "behavior" ) )
						{
						behavior_name = gpm->getStringValue( stateName , "behavior" );
						}
					}
	
				}

			if ( behavior_name.length() )
				{
				cls = getClass( currentState->getBehaviorName() );
				}
			//else if ( behavior )
			//	{
			//	behavior->End(*this);
			//	behavior = NULL;
			//	}
            

			if ( cls )
				{
				if ( currentState->numBehaviorParms() )
					{
					int i;
					Event *e = new Event( EV_Behavior_Args );

					for ( i = 1 ; i <= currentState->numBehaviorParms() ; i++ )
						e->AddString( currentState->getBehaviorParm( i ) );

					SetBehavior( ( Behavior * )cls->newInstance(), e );
					}
				else
					{
					SetBehavior( ( Behavior * )cls->newInstance() );
					}
				}
			else if ( behavior_name.length() )
				{
				gi.WDPrintf( "Invalid behavior name %s\n", behavior_name.c_str() );
				}


			// Setup the new torso behavior
			torsoBehavior_name = currentState->getTorsoBehaviorName();
			cls = 0;

			if ( torsoBehavior_name.length() )
				cls = getClass( currentState->getTorsoBehaviorName() );
         //else if ( torsoBehavior )
         //   {
         //  torsoBehavior->End(*this);
         //   torsoBehavior = NULL;
         //   }

			if ( cls )
				{
				if ( currentState->numTorsoBehaviorParms() )
					{
					int i;
					Event *e = new Event( EV_Behavior_Args );

					for ( i = 1 ; i <= currentState->numTorsoBehaviorParms() ; i++ )
						e->AddString( currentState->getTorsoBehaviorParm( i ) );

					SetTorsoBehavior( ( Behavior * )cls->newInstance(), e );
					}
				else
					{
					SetTorsoBehavior( ( Behavior * )cls->newInstance() );
					}
					
				}
			else if ( torsoBehavior_name.length() )
				{
				gi.WDPrintf( "Invalid torso behavior name %s\n", torsoBehavior_name.c_str() );
				}
			// Initialize some stuff for changing states



			InitState();
			}
/*
			// Setup the new head behavior
			headBehavior_name = currentState->getHeadBehaviorName();
			cls = 0;

			if ( headBehavior_name.length() )
				cls = getClass( currentState->getHeadBehaviorName() );
         else if ( headBehavior )
            {
            headBehavior->End(*this);
            headBehavior = NULL;
            }

			if ( cls )
				{
				if ( currentState->numHeadBehaviorParms() )
					{
					int i;
					Event *e = new Event( EV_Behavior_Args );

					for ( i = 1 ; i <= currentState->numHeadBehaviorParms() ; i++ )
						e->AddString( currentState->getHeadBehaviorParm( i ) );

					SetHeadBehavior( ( Behavior * )cls->newInstance(), e );
					}
				else
					{
					SetHeadBehavior( ( Behavior * )cls->newInstance() );
					}
					
				}
			else if ( headBehavior_name.length() )
				{
				gi.WDPrintf( "Invalid head behavior name %s\n", headBehavior_name.c_str() );
				}
			
			// Setup the new eye behavior
			eyeBehavior_name = currentState->getEyeBehaviorName();
			cls = 0;

			if ( eyeBehavior_name.length() )
				cls = getClass( currentState->getEyeBehaviorName() );
         else if ( eyeBehavior )
            {
            eyeBehavior->End(*this);
            eyeBehavior = NULL;
            }

			if ( cls )
				{
				if ( currentState->numEyeBehaviorParms() )
					{
					int i;
					Event *e = new Event( EV_Behavior_Args );

					for ( i = 1 ; i <= currentState->numEyeBehaviorParms() ; i++ )
						e->AddString( currentState->getEyeBehaviorParm( i ) );

					SetEyeBehavior( ( Behavior * )cls->newInstance(), e );
					}
				else
					{
					SetEyeBehavior( ( Behavior * )cls->newInstance() );
					}
					
				}
			else if ( eyeBehavior_name.length() )
				{
				gi.WDPrintf( "Invalid eye behavior name %s\n", eyeBehavior_name.c_str() );
				}

		
			// Setup the new torso behavior
			torsoBehavior_name = currentState->getTorsoBehaviorName();
			cls = 0;

			if ( torsoBehavior_name.length() )
				cls = getClass( currentState->getTorsoBehaviorName() );
         else if ( torsoBehavior )
            {
            torsoBehavior->End(*this);
            torsoBehavior = NULL;
            }

			if ( cls )
				{
				if ( currentState->numTorsoBehaviorParms() )
					{
					int i;
					Event *e = new Event( EV_Behavior_Args );

					for ( i = 1 ; i <= currentState->numTorsoBehaviorParms() ; i++ )
						e->AddString( currentState->getTorsoBehaviorParm( i ) );

					SetTorsoBehavior( ( Behavior * )cls->newInstance(), e );
					}
				else
					{
					SetTorsoBehavior( ( Behavior * )cls->newInstance() );
					}
					
				}
			else if ( torsoBehavior_name.length() )
				{
				gi.WDPrintf( "Invalid torso behavior name %s\n", torsoBehavior_name.c_str() );
				}
			// Initialize some stuff for changing states

			InitState();
			}
*/

		// See if we've SOMEHOW managed to get in a state with no behavior,
		// yet we're still playing a behavior. WTF.  Break out of the behavior
		// immediately if this is the case.
		behavior_name = currentState->getBehaviorName();
		if ( !behavior_name.length() )
			{
			GameplayManager *gpm = GameplayManager::getTheGameplayManager();
			str stateName = currentState->getName();
			str objname = getArchetype();

			stateName = objname + "." + stateName;
			if ( gpm->hasObject( stateName ) )
				{
				if ( gpm->hasProperty( stateName , "behavior" ) )
					{
					behavior_name = gpm->getStringValue( stateName , "behavior" );
					}
				}
			}

		if ( behavior && !behavior_name.length() )
			{
			EndBehavior();
			//behavior->End(*this);
			//behavior = NULL;
			}
            


		// Change the animation if it has changed
		currentanim = currentState->getLegAnim( *this, &conditionals );
		currentTorsoAnim = currentState->getTorsoAnim( *this, &conditionals );		

		// We need to store the stateAnimation in local variables because we won't actually change
		// the animation until the next frame update.  If we don't store them here, we'll reset them
		// every time we loop -- I tried moving this section outside of the while loop, but that didn't
		// work well either. 
		if ( deadflag ) return;

		if ( !GetActorFlag(ACTOR_FLAG_PLAYING_DIALOG_ANIM) )
			{
			if ( currentanim.length() && ( strcmp( stateLegAnim , currentanim.c_str() ) != 0 ) )
				{
				SetAnim( currentanim, EV_Anim_Done, legs );
				stateLegAnim = currentanim;
				}

			if ( currentTorsoAnim.length() && ( strcmp( stateTorsoAnim , currentTorsoAnim.c_str() ) != 0 ) )
				{
				SetAnim( currentTorsoAnim, EV_Torso_Anim_Done, torso );
				stateTorsoAnim = currentTorsoAnim;
				}
			}
			
		/*
		if ( (laststate != currentState) && !currentTorsoAnim.length() )
			{
			TorsoAnimName = "";
			animate->ClearTorsoAnim();
			}
		*/

		if ( showStates != DEBUG_NONE && laststate != currentState )
			_printDebugInfo(laststate->getName() , currentState->getName() , currentanim , currentTorsoAnim );

      }
 	while( laststate != currentState );
}



//--------------------------------------------------------------
// Name:		ProcessMasterStateMachine()
// Class:		Actor
//
// Description:	Processes our Master State Machine.  This file
//				is used to specify which state machine we will
//				actually run.  It CANNOT run behaviors or set
//				animations... It is only in place to set which
//				main state machine will run
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ProcessMasterStateMachine( void )
	{
	int count;
	State	*laststate = NULL;


	if ( !masterstatemap )
		return;

	if ( deadflag || !currentMasterState )
		return;

	if ( ( mode != ACTOR_MODE_AI ) && ( mode != ACTOR_MODE_IDLE ) )
		return;
	

	count = 0;
	do
		{
		// Since we could get into an infinite loop here, do a check to make sure we don't.

		count++;
		if ( count > 10 )
			{
			gi.WDPrintf( "Possible infinite loop in Master State '%s'\n", currentMasterState->getName() );
			if ( count > 50 )
				{
				gi.Error( ERR_DROP, "Stopping due to possible infinite state loop\n" );
				break;
				}
			}

		// Determine the next state to go to
		laststate = currentMasterState;

		
		currentMasterState = currentMasterState->Evaluate( *this, &master_conditionals );			
		if ( !currentMasterState )
			return;
			

		if ( laststate != currentMasterState )
			{
			laststate->ProcessExitCommands( this );
			lastMasterState = laststate;

			// Process entry commands of the new state
			currentMasterState->ProcessEntryCommands( this );
			InitMasterState();
			}
		
		} while( laststate != currentMasterState );

	}

//===================================================================================
// Behavior Management Functions
//   -- These Functions deal with managing the Actor's Behaviors
//===================================================================================

//
// Name:        SendMoveDone()
// Parameters:  CThread *script_thread
// Description: Notifies the script that the behavior is finished
//
void Actor::SendMoveDone( CThread *script_thread )
	{
	Event *event;

	if ( script_thread )
		{
		event = new Event( EV_MoveDone );
		event->AddEntity( this );
		script_thread->PostEvent( event, FRAMETIME );
      }
	}


//
// Name:        EndBehavior()
// Parameters:  None
// Description: Ends the current behavior
//
void Actor::EndBehavior( void	)
	{
	Event *event;
	if ( behavior )
		{
		behavior->End( *this );
		// If we are controlled, notify our controller of the behavior's ending.
		if ( _controller && (_controller == behavior->GetController()) )
		{
			event = new Event ( EV_Actor_BehaviorFinished );
			event->AddInteger( behaviorCode );
			event->AddString( behaviorFailureReason );
			_controller->ProcessEvent( event );
		}

		delete behavior;
		behavior = NULL;
		}



   // Required so that script threads will get the waitfor notification
	if ( scriptthread )
		{
			CThread *t = scriptthread;
			scriptthread = NULL;

         if ( t )
            {
			   event = new Event( EV_MoveDone );
			   event->AddEntity( this );
			   t->ProcessEvent( event );
            }
         }


   // Prevent previous behaviors from stopping the next behavior
   CancelEventsOfType( EV_Actor_EndBehavior );
	}


//
// Name:        EndHeadBehavior()
// Parameters:  None
// Description: Ends the current head behavior
//
void Actor::EndHeadBehavior( void )
	{

	if ( headBehavior )
		{
		headBehavior->End( *this );
		delete headBehavior;
		headBehavior = NULL;
		}

   // Prevent previous behaviors from stopping the next behavior
   CancelEventsOfType( EV_Actor_EndHeadBehavior );	
	}


//
// Name:        EndEyeBehavior()
// Parameters:  None
// Description: Ends the current eye behavior
//
void Actor::EndEyeBehavior( void	)
	{
	if ( eyeBehavior )
		{
		eyeBehavior->End( *this );
		delete eyeBehavior;
		eyeBehavior = NULL;
		}

   // Prevent previous behaviors from stopping the next behavior
   CancelEventsOfType( EV_Actor_EndEyeBehavior );	
	}


//
// Name:        EndTorsoBehavior()
// Parameters:  None
// Description: Ends the current torso behavior
//
void Actor::EndTorsoBehavior( void )
	{
	if ( torsoBehavior )
		{
		torsoBehavior->End( *this );
		delete torsoBehavior;
		torsoBehavior = NULL;
		}

   // Prevent previous behaviors from stopping the next behavior
   CancelEventsOfType( EV_Actor_EndTorsoBehavior );	
	}


//
// Name:        EndAllBehaviors()
// Parameters:  None
// Description: Ends all current behaviors
//
void Actor::EndAllBehaviors( void )
	{
	EndBehavior();
	EndHeadBehavior();
	EndEyeBehavior();
	EndTorsoBehavior();
	}


//
// Name:        SetBehavior()
// Parameters:  Behavior *newbehavior
//              Event    *startevent
//              CThread  *newthread
// Description: Sets the current behavior
//
void Actor::SetBehavior ( Behavior *newbehavior, Event *startevent, CThread *newthread	)
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		// Delete the unused stuff

		if ( newbehavior )
			delete newbehavior;
		if ( startevent )
			delete startevent;

		return;
		}

	// End any previous behavior, but don't call EV_MoveDone if we're using the same thread,
	// or we'll end THIS behavior
	if ( scriptthread == newthread )
		{
		scriptthread = NULL;
		}
	EndBehavior();

	behavior = newbehavior;
   behaviorCode = BEHAVIOR_EVALUATING;
	if ( behavior )
		{
		Wakeup();

		if ( startevent )
			{
			behavior->ProcessEvent( startevent );
			}
		currentBehavior = behavior->getClassname();
		if ( _controller ) behavior->SetController( _controller );
		behavior->SetSelf( this );
		behavior->Begin( *this );
		scriptthread = newthread;
		}
	}


//
// Name:        SetHeadBehavior()
// Parameters:  Behavior *newbehavior
//              Event    *startevent
//              CThread  *newthread
// Description: Sets the current head behavior
//
void Actor::SetHeadBehavior( Behavior *newHeadBehavior, Event *startevent, CThread *newthread )
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		// Delete the unused stuff

		if ( newHeadBehavior )
			delete newHeadBehavior;
		if ( startevent )
			delete startevent;

		return;
		}

	// End any previous behavior, but don't call EV_MoveDone if we're using the same thread,
	// or we'll end THIS behavior
	if ( scriptthread == newthread )
		{
		scriptthread = NULL;
		}

	if ( headBehavior )
		{
		currentHeadBehavior = headBehavior->getClassname();
		str newHeadBehaviorName = newHeadBehavior->getClassname();

		if ( currentHeadBehavior == newHeadBehaviorName )
			{
			if ( startevent )
				{
				headBehavior->ProcessEvent( startevent );
				}

			return;
			}
		}


	EndHeadBehavior();

	headBehavior = newHeadBehavior;
	if ( headBehavior )
		{
		Wakeup();

		if ( startevent )
			{
			headBehavior->ProcessEvent( startevent );
			}
		currentHeadBehavior = headBehavior->getClassname();
		headBehavior->Begin( *this );
		scriptthread = newthread;
		}
	}


//
// Name:        SetEyeBehavior()
// Parameters:  Behavior *newbehavior
//              Event    *startevent
//              CThread  *newthread
// Description: Sets the current eye behavior
//
void Actor::SetEyeBehavior ( Behavior *newEyeBehavior, Event *startevent, CThread *newthread	)   
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		// Delete the unused stuff

		if ( newEyeBehavior )
			delete newEyeBehavior;
		if ( startevent )
			delete startevent;

		return;
		}

	// End any previous behavior, but don't call EV_MoveDone if we're using the same thread,
	// or we'll end THIS behavior
	if ( scriptthread == newthread )
		{
		scriptthread = NULL;
		}
	EndEyeBehavior();

	eyeBehavior = newEyeBehavior;
	if ( eyeBehavior )
		{
		Wakeup();

		if ( startevent )
			{
			eyeBehavior->ProcessEvent( startevent );
			}
		currentEyeBehavior = eyeBehavior->getClassname();
		eyeBehavior->Begin( *this );
		scriptthread = newthread;
		}
	}


//
// Name:        SetTorsoBehavior()
// Parameters:  Behavior *newbehavior
//              Event    *startevent
//              CThread  *newthread
// Description: Sets the current torso behavior
//
void Actor::SetTorsoBehavior(	Behavior *newTorsoBehavior, Event *startevent, CThread *newthread	)   
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		// Delete the unused stuff

		if ( newTorsoBehavior )
			delete newTorsoBehavior;
		if ( startevent )
			delete startevent;

		return;
		}

	// End any previous behavior, but don't call EV_MoveDone if we're using the same thread,
	// or we'll end THIS behavior
	if ( scriptthread == newthread )
		{
		scriptthread = NULL;
		}
	EndTorsoBehavior();

	torsoBehavior = newTorsoBehavior;
	torsoBehaviorCode = BEHAVIOR_EVALUATING;
	if ( torsoBehavior )
		{
		//turnThinkOn();
		Wakeup();

		if ( startevent )
			{
			torsoBehavior->ProcessEvent( startevent );
			}
		currentTorsoBehavior = torsoBehavior->getClassname();
		torsoBehavior->Begin( *this );
		scriptthread = newthread;
		}
	}


//
// Name:        EndBehaviorEvent
// Parameters:  Event *ev
// Description: Calls EndBehavior
//
void Actor::EndBehaviorEvent( Event *ev )
	{
	EndBehavior();
	}


//
// Name:        EndHeadBehaviorEvent
// Parameters:  Event *ev
// Description: Calls EndHeadBehavior
//
void Actor::EndHeadBehaviorEvent( Event *ev )
	{
	EndHeadBehavior();
	}


//
// Name:        EndEyeBehaviorEvent
// Parameters:  Event *ev
// Description: Calls EndEyeBehavior
//
void Actor::EndEyeBehaviorEvent( Event *ev )
	{
   EndEyeBehavior();
	}


//
// Name:        EndTorsoBehaviorEvent
// Parameters:  Event *ev
// Description: Calls EndTorsoBehavior
//
void Actor::EndTorsoBehaviorEvent( Event *ev	)
	{
   EndTorsoBehavior();
	}


//
// Name:        NotifyBehavior()
// Parameters:  Event *ev
// Description: Tells the current behavior that the anim is done
//
void Actor::NotifyBehavior( Event *ev )
	{
	if ( behavior )
		{
		behavior->ProcessEvent( EV_Behavior_AnimDone );
		SetActorFlag( ACTOR_FLAG_ANIM_DONE, true );
		}
	}


//
// Name:        NotifyHeadBehavior()
// Parameters:  Event *ev
// Description: Tells the current head behavior that the anim is done
//
void Actor::NotifyHeadBehavior( Event *ev	)	
	{
	if ( headBehavior )
		{
		headBehavior->ProcessEvent( EV_Behavior_AnimDone );
		SetActorFlag( ACTOR_FLAG_ANIM_DONE, true );
		}
	}


//
// Name:        NotifyEyeBehavior()
// Parameters:  Event *ev
// Description: Tells the current eye behavior that the anim is done
//
void Actor::NotifyEyeBehavior( Event *ev )
	{
	if ( eyeBehavior )
		{
		eyeBehavior->ProcessEvent( EV_Behavior_AnimDone );
		SetActorFlag( ACTOR_FLAG_ANIM_DONE, true );
		}
	}


//
// Name:        NotifyTorsoBehavior()
// Parameters:  Event *ev
// Description: Tells the current torso behavior that the anim is done
//
void Actor::NotifyTorsoBehavior( Event *ev )
	{
	if ( torsoBehavior )
		{
		torsoBehavior->ProcessEvent( EV_Behavior_AnimDone );
		SetActorFlag( ACTOR_FLAG_TORSO_ANIM_DONE, true );
		}
	}




//***********************************************************************************************
//
// Actor type script commands
//
//***********************************************************************************************

void Actor::SetDialogMode( Event *ev )
	{
	str modeType = ev->GetString(1);
	if(stricmp(modeType,"anxious") == 0 )
		{
		DialogMode = DIALOG_MODE_ANXIOUS;
		return;
		}

	if(stricmp(modeType,"normal") == 0 )
		{
		DialogMode = DIALOG_MODE_NORMAL;
		return;
		}

	if(stricmp(modeType,"ignore") == 0)
		{
		DialogMode = DIALOG_MODE_IGNORE;
		SetActorFlag( ACTOR_FLAG_ALLOW_TALK, 0 );
		return;
		}
	
	gi.WDPrintf( "SetDialogMode has an unknown dialog type - - Valid strings are 'anxious', 'normal', or 'ignore'\n");
	gi.WDPrintf( "Defaulting to type 'normal'");
	
	DialogMode = DIALOG_MODE_NORMAL;
	}



void Actor::RunAlertThread ( Event *ev	)
	{
	if (alert_thread.length() )
		RunThread(alert_thread);
	}

void Actor::RunDamageThread ( void )
	{
	if ( ondamage_threshold > 0 )
		{
		if ( ( health <= ondamage_threshold ) && ondamage_thread.length() )
			RunThread( ondamage_thread );
		return;
		}
	
	if ( ondamage_thread.length() )
		RunThread( ondamage_thread );

	}





//***********************************************************************************************
//
// Targeting functions
//
//***********************************************************************************************

qboolean Actor::CloseToEnemy ( const Vector &pos, float howclose	)
	{
		// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( !IsEntityAlive( currentEnemy ) )
		{
		return false;
		}

	if ( WithinDistance( currentEnemy, howclose ) )
		{
		return true;
		}

	return false;
	}

void Actor::EyeOffset (	Event *ev )
	{
   eyeposition -= eyeoffset;
   eyeoffset = ev->GetVector( 1 );
   eyeposition += eyeoffset;
   }

qboolean Actor::EntityInRange ( Entity *ent,	float range, float min_height, float max_height , bool XYOnly )
	{
	float    r;
   Vector   delta , cent , enemyCent;
	float    height_diff;


	// Make sure the entity is alive

	if ( !IsEntityAlive( ent ) )
      {
		return false;
      }

	cent = centroid;
	enemyCent = ent->centroid;

	// See if the entity is in range
	if ( XYOnly )
		{
		cent.z = 0.0f;
		enemyCent.z = 0.0f;
		}

   delta = enemyCent - cent;

	if ( ( max_height != 0 ) || ( min_height != 0 ) )
		{
		height_diff = delta[ 2 ];

		if ( ( height_diff < min_height ) || ( height_diff > max_height ) )
         {
			return false;
         }

		delta[ 2 ] = 0;
		}

	r = delta * delta;

	return ( r < ( range * range ) );
	}



//***********************************************************************************************
//
// Thread based script commands
//
//***********************************************************************************************

void Actor::RunThread( Event *ev	)
	{
	str thread_name;
	thread_name = ev->GetString( 1 );
	RunThread(thread_name);
	}

void Actor::RunThread( const str &thread_name )
	{
	if ( thread_name.length() <= 0 )
		return;
	
	ExecuteThread(thread_name,true,this);
	
	//jhefty: scripting getcurrententity will now work, leaving old code commented
	//in case something magical is happening with CreateThread/DelayedStart

	/*CThread *thread;

	thread = Director.CreateThread( thread_name );
	
	 if ( thread )
		thread->DelayedStart( 0.0f );*/
	}



//***********************************************************************************************
//
// Path and node management
//
//***********************************************************************************************

PathNode *Actor::NearestNodeInPVS (	const Vector &pos	)
	{
	Vector	delta;
	PathNode	*node;
	PathNode	*bestnode = NULL;
	float		bestdist = 999999999.0f;
	float		dist;
	const int total = thePathManager.NumNodes();
	for ( int i = 0; i < total; i++ )
		{
		node = thePathManager.GetNode( i );
		if ( !node )
			continue;
		delta = node->origin - pos;
		dist = delta * delta;
		if ( dist < bestdist && gi.inPVS( node->origin, (Vector)pos ) )
			{
			bestnode = node;
			bestdist = dist;
			if ( dist < 16.0f )
				break;
			}
		}
	return bestnode;
	}

void Actor::SetPath( Path *newpath )
	{
	movementSubsystem->setPath( newpath );
	}

void Actor::ReserveNodeEvent(	Event *ev )
	{
	PathNode *node;
	Vector pos;

	pos = ev->GetVector( 1 );
	node = thePathManager.NearestNode( pos, this );

	if ( node && ( !node->entnum || ( node->entnum == entnum ) || ( node->occupiedTime < level.time ) ) )
		{
		// Mark node as occupied for a short time
		node->occupiedTime = level.time + ev->GetFloat( 2 );
		node->entnum = entnum;
		}
	}

void Actor::ReleaseNodeEvent( Event *ev )
	{
	PathNode *node;
	Vector pos;

	pos = ev->GetVector( 1 );
	node = thePathManager.NearestNode( pos, this );

	if ( node && ( node->entnum == entnum ) )
		{
		node->occupiedTime = 0;
		node->entnum = 0;
		}
	}

trace_t Actor::Trace( const Vector &end, const char *reason ) const
	{
	return Trace( origin, end, reason );
	}

trace_t Actor::Trace( const float distance, const char *reason ) const
	{
	Vector endPoint(orientation[0][0], orientation[0][1], orientation[0][2]);
	endPoint.normalize();
	endPoint *= distance;
	endPoint += origin;
	return Trace(endPoint, reason );
	}

trace_t Actor::Trace( const float angle, const float distance, const char *reason ) const
	{
	vec3_t end;
	RotatePointAroundVector( end, orientation[2], orientation[0], angle );
	Vector endPoint(end);
	endPoint.normalize();
	endPoint *= distance;
	endPoint += origin;
	return Trace(endPoint, reason );
	}

trace_t Actor::Trace( const Vector &begin, const Vector &end, const char *reason ) const
	{
	return Trace(begin, end, edict->clipmask, reason );
	}

trace_t Actor::Trace( const Vector &begin, const Vector &end, const int contentMask, const char *reason ) const
{
	Vector beginPoint;
	Vector endPoint;
	trace_t fullStepUpTrace;
	trace_t halfStepUpTrace;
	trace_t straightTrace;
	trace_t *bestTrace;
	float bestFraction;
	bool betterTrace;


	// Try the normal trace first

	beginPoint = begin + movementSubsystem->getStep();
	endPoint   = end   + movementSubsystem->getStep();

	fullStepUpTrace = G_Trace( beginPoint, mins , maxs , endPoint, this, contentMask, false, reason );

	bestTrace = &fullStepUpTrace;
	bestFraction = fullStepUpTrace.fraction;

	// If the first trace didn't work very well try it again but only step up half way

	if ( bestFraction < 1.0f || bestTrace->startsolid )
	{
		beginPoint = begin + ( movementSubsystem->getStep() / 2.0f );
		endPoint   = end   + ( movementSubsystem->getStep() / 2.0f );

		halfStepUpTrace = G_Trace( beginPoint, mins , maxs , endPoint, this, contentMask, false, reason );

		// See if this trace is the best one 

		if ( halfStepUpTrace.fraction > bestFraction && ( !halfStepUpTrace.startsolid || bestTrace->startsolid ) )
			betterTrace = true;
		else if ( !halfStepUpTrace.startsolid && bestTrace->startsolid )
			betterTrace = true;
		else
			betterTrace = false;

		if ( betterTrace )
		{
			bestTrace = &halfStepUpTrace;
			bestFraction = halfStepUpTrace.fraction;
		}
	}

	// If the second trace didn't work very well try it again but don't step up at all

	if ( bestFraction < 1.0f || bestTrace->startsolid )
	{
		beginPoint = begin;
		endPoint   = end;

		straightTrace = G_Trace( beginPoint, mins , maxs , endPoint, this, contentMask, false, reason );

		// See if this trace is the best one 

		if ( straightTrace.fraction > bestFraction && ( !straightTrace.startsolid || bestTrace->startsolid ) )
			betterTrace = true;
		else if ( !straightTrace.startsolid && bestTrace->startsolid )
			betterTrace = true;
		else
			betterTrace = false;

		if ( betterTrace )
		{
			bestTrace = &straightTrace;
			bestFraction = straightTrace.fraction;
		}
	}

	if ( g_showactortrace->integer )
	{
		G_DebugLine( bestTrace->endpos, endPoint,    1.0f, 0.0f, 0.0f, 1.0f );
		G_DebugLine( beginPoint, bestTrace->endpos , 0.0f, 0.0f, 1.0f, 1.0f );
		G_DebugLine( beginPoint, endPoint,    0.0f, 1.0f, 0.0f, 1.0f );
	}

	return *bestTrace;
}



//***********************************************************************************************
//
// Animation control functions
//
//***********************************************************************************************

void Actor::RemoveAnimDoneEvent( void )
	{
	animate->SetAnimDoneEvent( NULL );

	if ( newanimevent )
		{
		delete newanimevent;
		newanimevent = NULL;
		}

	last_anim_event_name = "";
	}

void Actor::ChangeAnim( void )
	{
	//float time;
	Vector totalmove;

	if ( ( newanimnum == -1 ) && ( newTorsoAnimNum == -1 ) )
		{
		return;
		}

	if ( newTorsoAnimNum != -1 )
		{
		// If we're changing to the same anim, don't restart the animation
		if ( ( newTorsoAnimNum == CurrentAnim(torso) ) && ( TorsoAnimName == newTorsoAnim ) && !( edict->s.torso_frame & FRAME_EXPLICIT ) )
			{
			animate->SetAnimDoneEvent( newTorsoAnimEvent , torso );
			}
		else
			{
			TorsoAnimName = newTorsoAnim;
			animate->NewAnim( newTorsoAnimNum, newTorsoAnimEvent, torso );			
			}

		// clear the new anim variables
		newTorsoAnimNum = -1;
		newTorsoAnim = "";
		newTorsoAnimEvent = NULL;
		}

	if ( newanimnum != -1 )
		{
		// If we're changing to the same anim, don't restart the animation
		if ( ( newanimnum == CurrentAnim(legs) ) && ( animname == newanim ) && !( edict->s.frame & FRAME_EXPLICIT ) )
			{
			animate->SetAnimDoneEvent( newanimevent );
			}
		else
			{
			animname = newanim;
			animate->NewAnim( newanimnum, newanimevent, legs );			
			//time = gi.Anim_Time( edict->s.modelindex, newanimnum );
			}

		// clear the new anim variables
		newanimnum = -1;
		newanim = "";
		newanimevent = NULL;

		}
	
	}

void Actor::AnimDone( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_ANIM_DONE, true );
	}

void Actor::TorsoAnimDone(	Event *ev )	
	{
	SetActorFlag( ACTOR_FLAG_TORSO_ANIM_DONE, true );
	}

qboolean Actor::SetAnim( const str &anim,	Event *ev, bodypart_t part, const float animationRate )
   {
   int num;
   if ( !anim.length() )
	   return false;

   if ( !GetActorFlag( ACTOR_FLAG_CAN_CHANGE_ANIM ) ) return false;

	num = gi.Anim_Random( edict->s.modelindex, anim.c_str() );
	
	if ( num != -1 )
		{
		if ( part == legs )
			{				
		   newanim = anim;
			newanimnum = num;
			animnum = newanimnum;

			if ( newanimevent )
				delete newanimevent;

			newanimevent = ev;

			if ( newanimevent )
				last_anim_event_name = newanimevent->getName();
			else
				last_anim_event_name = "";
			
			}
		
		if ( part == torso )
			{
			newTorsoAnim = anim;
			newTorsoAnimNum = num;

			if ( newTorsoAnimEvent )
				delete newTorsoAnimEvent;

			newTorsoAnimEvent = ev;

			if ( newTorsoAnimEvent )
				last_torso_anim_event_name = newTorsoAnimEvent->getName();
			else
				last_torso_anim_event_name = "";			
			}

		if ( actortype == IS_INANIMATE )
			{
			// inanimate objects change anims immediately
			ChangeAnim();
			}

		edict->s.animationRate = animationRate;
		return true;
		
		}

	warning( "Actor::SetAnim", "Actor \"%s\" has no anim named \"%s\"\n", model.c_str(), anim.c_str() );
	
	// kill the event
	if ( ev )
		{
		delete ev;
		}

	return false;
	}

void Actor::AnimateOnce( Event *ev )
{
	animate->RandomAnimate( ev->GetString( 1 ), EV_StopAnimating );
}

qboolean Actor::SetAnim( const str &anim, Event &ev, bodypart_t part, const float animationRate )
	{
   Event * event;

   event = new Event( ev );
   assert(event);

   return SetAnim( anim, event, part, animationRate );
	}

void Actor::SetAnim( Event *ev	)
{
	
	if ( ev->NumArgs() > 1 )
	{
		SetAnim( ev->GetString( 1 ), NULL, legs, ev->GetFloat(2) );
	}
	else
	{
		SetAnim( ev->GetString( 1 ) );
	}
	ChangeAnim();
}

void Actor::Anim( Event *ev )
	{
	Event *e;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			PostEvent( *ev, FRAMETIME );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		return;
		}

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		StartMode( ACTOR_MODE_SCRIPT );

		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	e->AddToken( ev->GetToken( 1 ) );

	SetBehavior( new PlayAnim, e, ev->GetThread() );
	}



//***********************************************************************************************
//
// Script conditionals
//
//***********************************************************************************************

void Actor::IfEnemyVisibleEvent( Event *ev )
	{
   	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();

	if ( currentEnemy )
		ev->ReturnInteger( sensoryPerception->CanSeeEntity( this , currentEnemy, true, true ) );	
	else
		ev->ReturnInteger( false );

	
	}

void Actor::IfNearEvent( Event *ev )
	{
	CThread        *thread;
	Entity			*ent;
	Entity			*bestent;
	float				bestdist;
	float				dist;
	str				name;
   Vector         delta;
	float				distance;
	TargetList		*tlist;
	int				n;
	int				i;

	thread = ev->GetThread();
	assert( thread );
	if ( !thread )
		{
		return;
		}

	name = ev->GetString( 1 );
	distance = ev->GetFloat( 2 );

	if ( name[ 0 ] == '*' )
		{
		ent = ev->GetEntity( 1 );
      ev->ReturnInteger( WithinDistance( ent, distance ) );
		}
	else if ( name[ 0 ] == '$' )
		{
		bestent = NULL;
		bestdist = distance * distance;

		tlist = world->GetTargetList( str( &name[ 1 ] ) );
		n = tlist->list.NumObjects();
		for( i = 1; i <= n; i++ )
			{
			ent = tlist->list.ObjectAt( i );
         delta = centroid - ent->centroid;
			dist = delta * delta;
			if ( dist <= bestdist )
				{
				bestent = ent;
				bestdist = dist;
				}
			}

      ev->ReturnInteger( ( bestent != NULL ) );
		}
	else
		{
		bestent = NULL;
		bestdist = distance * distance;

		ent = NULL;

		for( ent = findradius( ent, origin, distance ) ; ent ; ent = findradius( ent, origin, distance ) )
			{
			if ( ent->inheritsFrom( name.c_str() ) )
				{
            delta = centroid - ent->centroid;
			   dist = delta * delta;
				if ( dist <= bestdist )
					{
					bestent = ent;
					bestdist = dist;
					}
				}
			}

      ev->ReturnInteger( bestent != NULL );
		}
	}

void Actor::IfCanHideAtEvent( Event *ev )
	{
	PathNode *node;
	Vector pos;
	CThread *thread;
   bool result;

	thread = ev->GetThread();
	assert( thread );
	if ( !thread )
		{
		return;
		}

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	pos = ev->GetVector( 1 );
	node = thePathManager.NearestNode( pos, this );

   result = false;
	if ( sensoryPerception )
		{
		if ( node && ( node->nodeflags & ( AI_DUCK | AI_COVER ) ) && 
			!sensoryPerception->CanSeeEntity( pos , currentEnemy , true , true ) )
			{
			if ( !node->entnum || ( node->entnum == entnum ) || ( node->occupiedTime < level.time ) )
				{
				result = true;
				}
			}
		}

   ev->ReturnInteger( result );
	}

void Actor::IfEnemyWithinEvent( Event *ev	)
	{
		// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		{
      ev->ReturnInteger( false );
		return;
		}

   ev->ReturnInteger( WithinDistance( currentEnemy, ev->GetFloat( 1 ) ) );
	}

//***********************************************************************************************
//
// Sound reaction functions
//
//***********************************************************************************************

void Actor::NoPainSounds( Event *ev	)
	{
	SetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS, true );
	}

void Actor::HeardSound( Event *ev )
	{
	Vector location;
	int	 soundType = SOUNDTYPE_GENERAL;

	location = ev->GetVector( 2 );
	
	if (ev->NumArgs() > 2) 
		{
			soundType = ev->GetInteger( 3 );
		}
	
	Entity *soundEnt;
	Entity *theEntity;
	soundEnt = ev->GetEntity( 1 );

	theEntity = soundEnt;
	if ( soundEnt && soundEnt->isSubclassOf( Weapon ) )
		{
		Weapon *soundWeapon;
		soundWeapon = ( Weapon*)soundEnt;
		theEntity = soundWeapon->GetOwner();
		}

	
	sensoryPerception->Stimuli( STIMULI_SOUND, location, soundType );
	if( GetActorFlag( ACTOR_FLAG_NOISE_HEARD ) )
		{
		enemyManager->TryToAddToHateList( theEntity );	
		}

   //HeardDialog( soundType );

	}





void Actor::BroadcastAlert( float rad )
	{
	Vector enemypos;
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !( this->flags & FL_NOTARGET ) )
		{
		enemypos = currentEnemy->centroid;
		G_BroadcastAlert( this, centroid, enemypos, rad );
		}
	}

void Actor::BroadcastAlert( float rad,	int soundtype )
	{
	Vector enemypos;
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !( this->flags & FL_NOTARGET ) )
		{
		enemypos = currentEnemy->centroid;
		G_BroadcastSound( this, centroid, rad, soundtype );
		}
	}

void Actor::BroadcastAlert( Event *ev )
	{
	float rad = ev->GetFloat( 1 );
	BroadcastAlert( rad , SOUNDTYPE_ALERT );
	}

//***********************************************************************************************
//
// Pain and death related functions
//
//***********************************************************************************************

void Actor::Pain( Event *ev )
	{
	float damage;
	Entity *ent;
	int mod;
	Vector direction;
	Vector position;
	Vector dir;
	State	*tempState;
	bool	showPain;


	damage		= ev->GetFloat( 1 );
	ent			= ev->GetEntity( 2 );
	mod			= ev->GetInteger( 3 );
	position		= ev->GetVector( 4 );
	direction	= ev->GetVector( 5 );

	if ( ev->NumArgs() > 5 )
		{
		showPain = ev->GetBoolean( 6 );
		}
	else
		showPain = false;


	// Add to the players action level and (hit) count

	/* if ( damage && !deadflag && ent && ent->isSubclassOf( Player ) )
		{
		Player *player = (Player *)ent;

		//player->IncreaseActionLevel( damage / 4.0f );
		if ( player->p_heuristics )
			player->p_heuristics->IncrementShotsHit();		
		} */
	
	if ( deadflag )
		{
		// Do gib stuff

		if ( statemap )
			{
			tempState = statemap->FindState( "GIB" );

			if ( tempState )
				tempState = tempState->Evaluate( *this, &conditionals );

			if ( tempState )
				{
				tempState->ProcessEntryCommands( this );
				}
			}
		return;
		}

	if ( ( damage > 0.0f ) && ( next_pain_sound_time <= level.time ) && !GetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS ) )
		{
		next_pain_sound_time = level.time + 0.4f + G_Random( 0.2f );
		BroadcastSound();
		}

	
	if ( level.time >= _nextPlayPainSoundTime && !GetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS ))
		{
		_nextPlayPainSoundTime = level.time + _playPainSoundInterval;
		Sound( "snd_generalpain" );
		}

	if ( ( mod == MOD_BULLET ) && behavior && ( currentBehavior == "Pain" ) )
		{
		bullet_hits++;
		}

	// Determine which pain flags to set

	AddStateFlag( STATE_FLAG_SMALL_PAIN );

	if ( damage < pain_threshold )
		{
		if ( G_Random( 1.0f ) < ( damage / pain_threshold ) )
			{
			if ( ( means_of_death == MOD_SWORD ) || ( means_of_death == MOD_AXE ) || ( means_of_death == MOD_FIRESWORD ) ||
				  ( means_of_death == MOD_ELECTRICSWORD ) )
				pain_type = PAIN_BIG;
			else
				pain_type = PAIN_SMALL;
			AddStateFlag( STATE_FLAG_IN_PAIN );
			}
		}
	else
		{
		pain_type = PAIN_BIG;
		AddStateFlag( STATE_FLAG_IN_PAIN );
		}

	//-------------------------------------------------------------------
	// Pain Based on Damage Modification System:
	// -- Because I don't want to screw anyone over, I'm leaving
	// the old BIG_PAIN/SMALL_PAIN stuff in place, and it will
	// work like it always has, so nobody should be screwed by the 
	// changes I'm making
	//
	// However, in the future, we want to get away from this system
	// and use the damage modification system.  Basically, we have 
	// a boolean flag in this function, which is coming from
	// the DMS.  If it's true, then I'm setting the SHOW_PAIN state flag
	// to true.  To show pain, from the state machine, use the SHOW_PAIN
	// conditional
	//--------------------------------------------------------------------
	
	// Check for GPM Pain Override Here
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( gpm->hasObject(getArchetype()) )
		{
		str propName = MOD_NumToName(mod);
		float painChanceForActor = 0.0f;
		
		if ( propName.length() )
			{
			str objName;
			objName = getArchetype();
			objName += ".PainChance";

			if ( gpm->hasObject( objName ) )
				{
				if ( gpm->hasProperty( objName , propName ) )
					painChanceForActor = gpm->getFloatValue( objName, propName );
				}
			}

		if ( G_Random() <= painChanceForActor )
			showPain = true;
		else 
			showPain = false;
		}

	if ( ( level.time >= next_forced_pain_time ) || ( level.time >= next_pain_time && showPain ) )
		{
		next_pain_time = level.time + min_pain_time;
		next_forced_pain_time = level.time + max_pain_time;
		AddStateFlag( STATE_FLAG_SHOW_PAIN );
		}
		

	// Determine pain angles

	if ( Vector( position - centroid ).length() > 1.0f )
		dir = centroid - position;
	else
		dir = direction;

	dir = dir * -1.0f;

	pain_angles = dir.toAngles();

	pain_angles[YAW]   = AngleNormalize180( angles[YAW] - pain_angles[YAW] );
	pain_angles[PITCH] = AngleNormalize180( angles[PITCH] - pain_angles[PITCH] );
	}

void Actor::StunEvent( Event *ev	)
	{
	float time;

	time = ev->GetFloat( 1 );

	SetActorFlag( ACTOR_FLAG_STUNNED, true );

	stunned_end_time = level.time + time;
	}

void Actor::CheckStun( void )
	{
	if ( GetActorFlag( ACTOR_FLAG_STUNNED ) && ( stunned_end_time <= level.time ) )
		SetActorFlag( ACTOR_FLAG_STUNNED, false );
	}

void Actor::Dead( Event *ev )
	{
   Vector   min, max;

   // stop animating legs
   animate->StopAnimatingAtEnd();

	// Make sure we can walk through this guys corpse
	edict->clipmask = MASK_DEADSOLID;
	if ( edict->solid != SOLID_NOT )
		setContents( CONTENTS_CORPSE );

	if ( edict->s.torso_anim & ANIM_BLEND )
		animate->StopAnimatingAtEnd( torso );

	edict->s.eFlags |= EF_DONT_PROCESS_COMMANDS;

	if ( !groundentity && ( velocity != vec_zero ) && ( movetype != MOVETYPE_STATIONARY ) )
		{
		// wait until we hit the ground
		PostEvent( EV_Actor_Dead, FRAMETIME );
		return;
		}

	// don't allow them to fly, think, or swim anymore
	flags &= ~( FL_SWIM | FL_FLY );
	turnThinkOff();

   deadflag = DEAD_DEAD;
   setMoveType( MOVETYPE_NONE );
   setOrigin( origin );

	if ( trigger )
      {
		trigger->ProcessEvent( EV_Remove );
      }

	if ( spawnparent )
		PostEvent( EV_Actor_Fade, .5f );
	else
		PostEvent( EV_Actor_Fade, 5.0f );
	}

void Actor::KilledEffects( Entity *attacker )
   {
   Entity   *ent;
   Event    *event;
	str		target_name;

   if ( g_debugtargets->integer )
      {
      G_DebugTargets( this, "Actor::KilledEffects" );
      }

   //
   // kill the killtargets
   //
	target_name = KillTarget();
	if ( target_name && strcmp( target_name, "" ) )
		{
      ent = NULL;
		do
			{
			ent = G_FindTarget( ent, target_name );
			if ( !ent )
				{
				break;
				}
			ent->PostEvent( EV_Remove, 0.0f );
			}
		while ( 1 );
		}

   //
   // fire targets
   //
	target_name = Target();
	if ( target_name && strcmp( target_name, "" ) )
		{
      ent = NULL;
		do
			{
			ent = G_FindTarget( ent, target_name );
			if ( !ent )
				{
				break;
				}

			event = new Event( EV_Activate );
			event->AddEntity( attacker );
			ent->PostEvent( event, 0.0f );
			}
		while ( 1 );
		}
   //
   // see if we have a kill_thread
   //
	if ( kill_thread.length() > 1 )
      {
      CThread * thread;
      //
      // create the thread, but don't start it yet
      //
      thread = ExecuteThread( kill_thread, false, this );
      if ( !thread )
         warning( "Killed", "could not process kill_thread" );

      }
   }

void Actor::Killed( Event *ev )
   {
   Vector   position;
	ClassDef *cls;
	str deathanim;
	str newdeathanim;
   Entity *attacker;
	float damage;
	qboolean fallingDeath;
	Weapon *weapon = 0;

	attacker = ev->GetEntity( 1 );
	damage   = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 4 )
		fallingDeath = ev->GetBoolean( 5 );
	else
	   fallingDeath = false;

	if ( ev->NumArgs() > 5 )
		weapon = (Weapon *)ev->GetEntity( 6 );

	// Update boss health if necessary

	if ( GetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH ) && max_boss_health )
		{
		Player *pl = GetPlayer( 0 );
		if ( !pl || ( origin - pl->origin ).lengthSquared() <= 6000.0f * 6000.0f )
			{
			char bosshealth_string[20];
			snprintf( bosshealth_string, sizeof( bosshealth_string ), "%.5f", health / max_boss_health );
			gi.cvar_set( "bosshealth", bosshealth_string );
			}
		}

	//if the actor is a teammate, update the teammates killed #.
	//We dont who the attacker is. 
	if(actortype == IS_TEAMMATE)
	{
		Player* player;
		player = GetPlayer(0);

		if(player->p_heuristics)
		{
			player->p_heuristics->IncrementTeammatesKilled();
		}
		if( player->client )
		{
			++player->client->ps.stats[ STAT_TEAMMATES_KILLED ];
		}
	}
	else
	{
		UnreserveCurrentHelperNode();
	}
	
	// Add to the players action level

	if ( damage && attacker && attacker->isSubclassOf( Player ) )
		{
		Player *player = (Player *)attacker;
	   
		//player->IncreaseActionLevel( damage / 4.0f );

		// Calculate the number of points for this kill (0, if we're not using,
		// the gameplay system).
		float points = 0.0f;
		GameplayManager *gpm = GameplayManager::getTheGameplayManager();
		GameplayFormulaData fd(player, this, weapon, player->getAttackType());
		if ( gpm->hasObject(player->getArchetype()) && gpm->hasFormula("Points"))
			points = gpm->calculate("Points", fd);
		player->AwardPoints((int)points);

		if(actortype == IS_ENEMY)
			{
			if(player->p_heuristics)
				{
				player->p_heuristics->IncrementEnemiesKilled();
				}
			if( player->client )
				{
				++player->client->ps.stats[ STAT_ENEMIES_KILLED ];
				}
			}
		}

	if ( damage && attacker && attacker->isSubclassOf( Actor ) )
		{
		Actor *actor = (Actor*)attacker;

		actor->InContext( "killedenemy" , 0 );
		}

	// If we have a behavior going for some reason, kill it now.
//	if ( behavior )
//		{
//		behavior->End(*this);
//		behavior = NULL;
//		}

	if ( attacker )
		KilledEffects( attacker );

	if ( next_pain_sound_time <= level.time && !GetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS ) )
		{
		next_pain_sound_time = level.time + 0.4f + G_Random( 0.2f );
		BroadcastSound();
		}

	if ( !GetActorFlag( ACTOR_FLAG_DIE_COMPLETELY ) )
		return;

	// See if means of death should be bumped up from MOD_BULLET to MOD_FAST_BULLET

	if ( means_of_death == MOD_BULLET )
		{
		if ( bullet_hits < 5 )
			bullet_hits = 0;

		if ( (int)G_Random( 100 ) < ( bullet_hits * 10 ) )
			means_of_death = MOD_FAST_BULLET;
		}

	if ( means_of_death == MOD_ELECTRIC )
	{
		Event *event;

		event = new Event( EV_DisplayEffect );
		event->AddString( "electric" );
		ProcessEvent( event );

		event = new Event( EV_DisplayEffect );
		event->AddString( "noelectric" );
		PostEvent( event, 3.0f + G_Random( 2.0f ) );
	}

	if	(
		means_of_death == MOD_EXPLOSION       ||
		means_of_death == MOD_SMALL_EXPLOSION ||
		means_of_death == MOD_PLASMASHOTGUN 
		)
		{
		float chance = G_Random();
		if ( chance >= .45 )
			{
			Vector attackerToSelf = origin - attacker->origin;
			attackerToSelf.z = deathKnockbackVerticalValue;
			attackerToSelf.normalize();
			attackerToSelf *= deathKnockbackHorizontalValue;
			velocity = attackerToSelf;
			}
		}

	// Make sure all bones are put back in their normal positions

	if ( edict->s.bone_tag[ ACTOR_MOUTH_TAG ] != -1 )
		SetControllerAngles( ACTOR_MOUTH_TAG, vec_zero );

	if ( edict->s.bone_tag[ ACTOR_HEAD_TAG ] != -1 )
		SetControllerAngles( ACTOR_HEAD_TAG, vec_zero );

	if ( edict->s.bone_tag[ ACTOR_TORSO_TAG ] != -1 )
		SetControllerAngles( ACTOR_TORSO_TAG, vec_zero );

	if ( edict->s.bone_tag[ ACTOR_LEYE_TAG ] != -1 )
		SetControllerAngles( ACTOR_LEYE_TAG, vec_zero );

	if ( edict->s.bone_tag[ ACTOR_REYE_TAG ] != -1 )
		SetControllerAngles( ACTOR_REYE_TAG, vec_zero );


	
	if ( !fallingDeath )
		{
		// Stop behavior
		cls = getClass( "idle" );
		SetBehavior( ( Behavior * )cls->newInstance() );
		}
	
	 //If the MissionFailed keeps coming up, make sure the tiki file is set correctly,
	if ( !GetActorFlag( ACTOR_FLAG_ALLOWED_TO_KILL ) && attacker && attacker->isSubclassOf( Player ) )
		G_MissionFailed( "CivilianKilled" ); 

	// don't allow them to fly or swim anymore
	flags &= ~( FL_SWIM | FL_FLY );

	deadflag = DEAD_DYING;

	groundentity = NULL;

	edict->svflags |= SVF_DEADMONSTER;

	stopStasis();

	if ( !GetActorFlag( ACTOR_FLAG_STAYSOLID ) )
		{
		edict->clipmask = MASK_DEADSOLID;

		if ( edict->solid != SOLID_NOT )
			setContents( CONTENTS_CORPSE );
		}

	// Stop the actor from talking

	if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
		{
		CancelEventsOfType( EV_SetControllerAngles );
		StopSound( CHAN_DIALOG );
		}
	
	// Remove the actor from it's group
	//groupcoordinator->RemoveEntityFromGroup( this , GetGroupID() );
	groupcoordinator->MemberDied( this , GetGroupID() );

	if ( !fallingDeath )
		{
		deathanim = "death";

      if ( GetActorFlag( ACTOR_FLAG_IN_ALCOVE ) )
         deathanim = "death_alcove";

		// See if this actor has a death state in its state machine

		if ( statemap )
			{
			int count = 0;
			State	*temp_state;
			State	*last_temp_state = NULL;
			str temp_anim;

			if ( behavior )
				{
				behavior->End( *this );
				delete behavior;
				behavior = NULL;
				}

			if ( torsoBehavior )
				{
				torsoBehavior->End( *this );
				delete torsoBehavior;
				torsoBehavior = NULL;
				}

			temp_state = statemap->FindState( "DEATH" );

			if ( temp_state )
				{
				do
					{
					count++;
					if ( count > 50 )
						{
						gi.Error( ERR_DROP, "Stopping due to possible infinite state loop in death state\n" );
						break;
						}

					// Process the current state
					if ( last_temp_state != temp_state )
						{
						// Get the new animation name

						temp_anim = temp_state->getLegAnim( *this, &conditionals );

						if ( temp_anim.length() )
							newdeathanim = temp_anim;

						// Process exit commands of the last state

						if ( last_temp_state )
							last_temp_state->ProcessExitCommands( this );

						// Process the entry commands of the new state

						temp_state->ProcessEntryCommands( this );
						}

					// Determine the next state to go to

					last_temp_state = temp_state;
					temp_state = temp_state->Evaluate( *this, &conditionals );
					}
					while ( last_temp_state != temp_state );
				}

			if ( newdeathanim.length() > 0 )
				deathanim = newdeathanim;
			}

		// Play the death animation
		
		if ( animate )
			{
			animate->ClearTorsoAnim();
         animate->ClearLegsAnim();
			}
		SetAnim( deathanim, EV_Actor_Dead , legs);

		ChangeAnim();
		}
	
	// See if we were spawned by another actor

	if ( spawnparent )
		{
		spawnparent->num_of_spawns--;
		}

	// See if we should notify others

	if ( GetActorFlag( ACTOR_FLAG_NOTIFY_OTHERS_AT_DEATH ) )
		NotifyOthersOfDeath();
	
	// Do Game Specific Death Stuff
	if ( gameComponent && attacker )
		gameComponent->HandleDeath( attacker );

	SpawnItems();
	DropItemsOnDeath();

	if ( means_of_death == MOD_GIB )
		{
		Event *event;
		int i;

		if ( blood_model.length() == 0 )
			blood_model = "fx/fx_bspurt.tik";

		if ( max_gibs == 0 )
			max_gibs = 4;

		for( i = 0 ; i < 4 ; i++ )
			{
			event = new Event( EV_Sentient_SpawnBloodyGibs );
			event->AddInteger( max_gibs );
			ProcessEvent( event );
			}

		PostEvent( EV_Remove, 0.0f );
		}

   	//Gotta Make Sure that this guy dies if it's from a falling death
	if ( fallingDeath )
		{
		PostEvent ( EV_Actor_Dead, 0.0f );
		PostEvent ( EV_Remove , 5.0f );
		}
   }

qboolean Actor::RespondToHitscan( void )
	{
	//First Check our response chance value, we may not need to do anything at all
	if( G_Random() > hitscan_response_chance )
		{
		SetActorFlag( ACTOR_FLAG_INCOMING_HITSCAN , false );
		return false;
		}
	

	//Let the Statemachine tell us what to do
	if ( statemap )
		{

		State	*temp_state;
		temp_state = statemap->FindState( "INCOMING_HITSCAN" );

		if ( temp_state )
			{
			SetActorFlag( ACTOR_FLAG_RESPONDING_TO_HITSCAN, true );
			currentState = temp_state;
			ProcessActorStateMachine();
			}
		else
			{
			SetActorFlag( ACTOR_FLAG_INCOMING_HITSCAN , false );
			return false;
			}
		}

	//Lastly clear our flag
	SetActorFlag( ACTOR_FLAG_INCOMING_HITSCAN , false );
	SetActorFlag( ACTOR_FLAG_RESPONDING_TO_HITSCAN, false );

	return true;	
	}

void Actor::HandleGameSpecificEvent( Event *ev )
	{
	if ( gameComponent )
		gameComponent->HandleEvent( ev );
	}

void Actor::SetHitscanResponse( Event *ev )
	{
	hitscan_response_chance = ev->GetFloat ( 1 );

	if (hitscan_response_chance > 1.0f )
		hitscan_response_chance = 1.0f;

	if (hitscan_response_chance < 0.0f )
		hitscan_response_chance = 0.0f;
	}

void Actor::SetDieCompletely(	Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_DIE_COMPLETELY, ev->GetBoolean( 1 ) );
	}

void Actor::SetBleedAfterDeath( Event *ev	)
	{
	SetActorFlag( ACTOR_FLAG_BLEED_AFTER_DEATH, ev->GetBoolean( 1 ) );
	}

void Actor::SpawnGib( Event *ev )
	{
	RealSpawnGib( false, ev );
	}

void Actor::SpawnGibAtTag(	Event *ev )
	{
	RealSpawnGib( true, ev );
	}

void Actor::RealSpawnGib( qboolean use_tag, Event *ev	)
	{
	str tag_name;
	Gib *gib;
	Entity *ent = NULL;
	Vector final_gib_offset;
	Vector orig;
	Vector dir;
	int current_arg;
	float final_pitch;
	float vel;
	trace_t trace;
	float time;
	float pitch_change;
	float pitch_vel;
	str attach_tag_name;
	Vector offset;
	str cap_name;
	float width;
	const char *current_arg_str;
	int current_surface;
	const char *current_surface_name;
	qboolean use_blood;
	str blood_name;
	str blood_splat_name;
	str blood_model_name;
	float blood_splat_size;
	Vector gib_mins;
	Vector gib_maxs;
	float m;
	qboolean at_least_one_visible_surface = false;
	int surface_length;
	int tagnum;
	orientation_t orn;
	float raw_offset;
	Vector raw_offset_dir;
	Vector real_tag_pos;
	Vector real_tag_dir;
	Vector real_tag_angles;

	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, true );

	if ( !com_blood->integer )
		return;

	if ( GetActorFlag( ACTOR_FLAG_FADING_OUT ) )
		return;

	if ( ev->NumArgs() < 5 )
		return;

	if ( use_tag )
		{
		attach_tag_name = ev->GetString( 1 );
		raw_offset      = ev->GetFloat( 2 );
		width           = ev->GetFloat( 3 );

		// Get all the tag information

		tagnum = gi.Tag_NumForName( edict->s.modelindex, attach_tag_name.c_str() );

		if ( tagnum == -1 )
			return;

		GetRawTag( tagnum, &orn );
		GetTag( tagnum, &real_tag_pos, &real_tag_dir );

		real_tag_angles = real_tag_dir.toAngles();

		// Determine the final pitch of the gib

		final_pitch = AngleNormalize180( angles[PITCH] - real_tag_angles[PITCH] );

		// Determine the offset of the gib

		raw_offset_dir = orn.axis[0];

		offset = orn.origin;
		offset += raw_offset * raw_offset_dir;
		MatrixTransformVector( offset, orientation, orig );
		orig += origin;
		}
	else
		{
		offset      = ev->GetVector( 1 );
		final_pitch = ev->GetFloat( 2 );
		width       = ev->GetFloat( 3 );

		MatrixTransformVector( offset, orientation, orig );
		orig += origin;
		}

	// Determine the mass

	m = mass;

	if ( m < 50.0f )
		m = 50.0f;
	else if ( m > 250.0f )
		m = 250.0f;

	// Determine which blood spurt & splat to use for the gib

	blood_name       = GetBloodSpurtName();
	blood_splat_name = GetBloodSplatName();
	blood_splat_size = GetBloodSplatSize();

	if ( blood_name.length() && blood_splat_name.length() )
		use_blood = true;
	else
		use_blood = false;

	if ( GetActorFlag( ACTOR_FLAG_BLEED_AFTER_DEATH ) )
		blood_model_name = blood_model;

	// Get the mins and maxs for this gib

	gib_mins = Vector( -width, -width, -width );
	gib_maxs = Vector(  width,  width,  width );

	// Make sure we can spawn in a gib here

	trace = G_Trace( orig, gib_mins, gib_maxs, orig, NULL, MASK_DEADSOLID, false, "spawngib" );

	if ( trace.allsolid || trace.startsolid )
		return;

	// Make sure at least one of the surfaces is not hidden

	for( current_arg = 5 ; current_arg <= ev->NumArgs() ; current_arg++ )
		{
		current_arg_str = ev->GetString( current_arg );

		for( current_surface = 0 ; current_surface < numsurfaces ; current_surface++ )
			{
			current_surface_name = gi.Surface_NumToName( edict->s.modelindex, current_surface );

			if ( current_arg_str[ strlen( current_arg_str ) - 1 ] == '*' )
				surface_length = strlen( current_arg_str ) - 1;
			else
				surface_length = strlen( current_arg_str );

			if ( Q_stricmpn( current_surface_name, current_arg_str, surface_length ) == 0 )
				{
				if ( !( edict->s.surfaces[ current_surface ] & MDL_SURFACE_NODRAW ) )
					at_least_one_visible_surface = true;
				}
			}
		}

	if ( !at_least_one_visible_surface )
		return;

	// Determine time till it hits the ground

	vel = 100.0f + G_Random( 200.0f * ( 2.0f - ( ( m - 50.0f ) / 200.0f ) ) );

	time = SpawnGetTime( vel , orig, gib_mins, gib_maxs );

	// Flip final pitch 180 degrees?

	if ( G_Random() > .5f )
		{
		final_pitch += 180.0f;
		final_pitch = AngleNormalize360( final_pitch );
		}

	// Calculate the pitch change and velocity

	pitch_change = AngleNormalize180( final_pitch - angles[PITCH] );
	pitch_vel = pitch_change / time;

	// Spawn in the hidden gib

	gib = new Gib( "", use_blood, blood_name, blood_model_name, blood_splat_name, blood_splat_size, final_pitch );

	gib->setOrigin( orig );

	gib->angles[PITCH] = angles[PITCH];
	gib->angles[ROLL]  = 0;

	if ( use_tag )
		gib->angles[YAW]   = real_tag_angles[YAW];
	else
		gib->angles[YAW]   = angles[YAW];

	gib->setAngles( gib->angles );

	gib->velocity  = Vector( G_CRandom( 150.0f * ( 2.0f - ( ( m - 50.0f ) / 200.0f ) ) ), 
			G_CRandom( 150.0f * ( 2.0f - ( ( m - 50.0f ) / 200.0f ) ) ), vel );
	gib->avelocity = Vector( pitch_vel, G_CRandom( 300.0f ), 0.0f );

	gib->setSize( gib_mins, gib_maxs );

	gib->edict->svflags |= SVF_DEADMONSTER;
	gib->edict->clipmask = MASK_DEADSOLID;

	gib->setSolidType( SOLID_BBOX );
	gib->setContents( CONTENTS_SHOOTABLE_ONLY );
	gib->link();

	// Spawn in the visible gib

	ent = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	ent->setModel( model );

	// Make sure the init stuff in the tiki get processed now

	//ent->ProcessPendingEvents();
	ent->CancelPendingEvents();

	// Make sure no client side commands are processed

	ent->edict->s.eFlags |= EF_DONT_PROCESS_COMMANDS;

	// Set the animation to the current anim & frame of the actor	
	ent->animate->RandomAnimate( animate->AnimName() );
	ent->animate->SetFrame( CurrentFrame() );

	ent->setAngles( angles );
	ent->bind( gib, true );
	ent->gravity = 0;

	final_gib_offset = offset * -1.0f;
	ent->setOrigin( final_gib_offset );

	ent->setMoveType( MOVETYPE_BOUNCE );
	ent->setSolidType( SOLID_NOT );
	ent->showModel();

	// Hide all of the surfaces on the gib

	ent->SurfaceCommand( "all", "+nodraw" );

	cap_name = ev->GetString( 4 );

	// Show the cap surface on the gib and the actor

	if ( cap_name.length() )
		{
		ent->SurfaceCommand( cap_name.c_str(), "-nodraw" );

		SurfaceCommand( cap_name.c_str(), "-nodraw" );
		}

	// Show and hide all of the rest of the necessary surfaces

	for ( current_arg = 5 ; current_arg <= ev->NumArgs() ; current_arg++ )
		{
		current_arg_str = ev->GetString( current_arg );

		if ( current_arg_str[ strlen( current_arg_str ) - 1 ] == '*' )
			surface_length = strlen( current_arg_str ) - 1;
		else
			surface_length = strlen( current_arg_str );

		for( current_surface = 0 ; current_surface < numsurfaces ; current_surface++ )
			{
			current_surface_name = gi.Surface_NumToName( edict->s.modelindex, current_surface );

			if ( Q_stricmpn( current_surface_name, current_arg_str, surface_length ) == 0 )
				{
				if ( !( edict->s.surfaces[ current_surface ] & MDL_SURFACE_NODRAW ) )
					{
					// Show this surface on the gib
					ent->SurfaceCommand( current_surface_name, "-nodraw" );

					// Hide this surface on the actor
					SurfaceCommand( current_surface_name, "+nodraw" );
					}
				}
			}
		}

	// Make sure the gibs go away after a while

	if ( GetActorFlag( ACTOR_FLAG_DEATHFADE ) )
		{
		ent->PostEvent( EV_Fade, 10.0f );
		gib->PostEvent( EV_Fade, 10.5f );
		}
	else if ( GetActorFlag( ACTOR_FLAG_DEATHSHRINK ) )
		{
		ent->PostEvent( EV_FadeOut, 10.0f );
		gib->PostEvent( EV_FadeOut, 10.5f );
		}
	else
		{
		ent->PostEvent( EV_Unbind, 10.0f );
		ent->PostEvent( EV_DeathSinkStart, 12.0f );
		gib->PostEvent( EV_Remove, 10.5f );
		}

	// Mark the spawn as being successful

	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, false );

	// Play the severed sound

	ent->Sound( "impact_sever", CHAN_BODY );
	}

void Actor::SpawnNamedGib(	Event *ev )
	{
	str gib_name;
	str tag_name;
	Gib *gib;
	Vector orig;
	float final_pitch;
	float vel;
	trace_t trace;
	float time;
	float pitch_change;
	float pitch_vel;
	float width;
	Vector gib_mins;
	Vector gib_maxs;


	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, true );
   
   /*
	if ( !com_blood->integer )
		return;
   */

	if ( GetActorFlag( ACTOR_FLAG_FADING_OUT ) )
		return;

	// Get all of the parameters

	gib_name      = ev->GetString( 1 );
	tag_name      = ev->GetString( 2 );
	final_pitch   = ev->GetFloat( 3 );
	width         = ev->GetFloat( 4 );

	// Get the tag position

	GetTag( tag_name, &orig );

	// Get the mins and maxs for this gib

	gib_mins = Vector( -width, -width, -width );
	gib_maxs = Vector(  width,  width,  width );

	// Make sure we can spawn in a gib here

	trace = G_Trace( orig, gib_mins, gib_maxs, orig, NULL, MASK_DEADSOLID, false, "spawnnamedgib1" );

	if ( trace.allsolid || trace.startsolid )
		SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, true );

	// Determine time till it hits the ground

	vel = 400.0f + G_Random( 400.0f );

	time = SpawnGetTime( vel , orig, gib_mins, gib_maxs );

	pitch_change = AngleNormalize180( final_pitch - angles[PITCH] );
	pitch_vel    = pitch_change / time;

	// Spawn the gib

	gib = new Gib( gib_name, false, "", "", "", final_pitch );

	gib->setOrigin( orig );
	gib->setAngles( angles );

	gib->velocity  = Vector( G_CRandom( 200.0f ), G_CRandom( 200.0f ), vel );
   gib->avelocity = Vector( pitch_vel, G_CRandom( 300.0f ), 0.0f );

	gib->edict->svflags |= SVF_DEADMONSTER;
	gib->edict->clipmask = MASK_DEADSOLID;

	gib->setSolidType( SOLID_BBOX );
   gib->setContents( CONTENTS_CORPSE );

	// Make sure the gib goes away after a while

	if ( GetActorFlag( ACTOR_FLAG_DEATHFADE ) )
		gib->PostEvent( EV_Fade, 10.0f );
	else if ( GetActorFlag( ACTOR_FLAG_DEATHSHRINK ) )
		gib->PostEvent( EV_FadeOut, 10.0f );
	else
		gib->PostEvent( EV_DeathSinkStart, 10.0f );

	// Mark the spawn as being successful

	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, false );
	}

float Actor::SpawnGetTime( float vel, const Vector &orig, const Vector &gib_mins, const Vector &gib_maxs )
	{
	float grav;
	Vector end_pos;
	Vector dir;
	float time;
	float other;
	trace_t trace;
	float dist;

	grav = -sv_currentGravity->value;

	end_pos = orig;
	end_pos[2] = -10000.0f;

	trace = G_Trace( orig, gib_mins, gib_maxs, end_pos, NULL, MASK_DEADSOLID, false, "SpawnGetTime" );

	end_pos = trace.endpos;

	dir = end_pos - orig;
	dist = dir.length();

	time = ( ( grav / -20.0f ) - vel ) / grav;

	other = sqrt( ( grav / 20.0f + vel ) * ( grav / 20.0f + vel ) - ( 2.0f * grav * dist ) );

	time = time - ( other / grav );

	return time;
	}

void Actor::SpawnBlood(	Event *ev )
	{
	str blood_name;
	str tag_name;
	qboolean use_last_result = false;
	Event *attach_event;


	if ( !com_blood->integer )
		return;

	blood_name = ev->GetString( 1 );
	tag_name   = ev->GetString( 2 );

	// See if we care about the last spawn working or not

	if ( ev->NumArgs() > 2 )
		use_last_result = ev->GetBoolean( 3 );

	if ( use_last_result && GetActorFlag( ACTOR_FLAG_SPAWN_FAILED ) )
		return;

	// Spawn the blood

	attach_event = (Event *)new Event( EV_AttachModel );

	attach_event->AddString( blood_name );
	attach_event->AddString( tag_name );
	attach_event->AddInteger( 1 );
	attach_event->AddString( "" );
	attach_event->AddInteger( 0 );
	attach_event->AddInteger( 5 );
	PostEvent( attach_event, 0.0f );
	}

void Actor::RemoveUselessBody( Event *ev )
   {

   PostEvent( EV_FadeOut, 5.0f );
   }

void Actor::SetPainThresholdEvent( Event *ev )
   {
	pain_threshold = ( ev->GetFloat( 1 ) );
   }

void Actor::SetKillThreadEvent( Event *ev )
   {
   kill_thread = ev->GetString( 1 );
   }

void Actor::DeathFadeEvent( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_DEATHFADE, true );
	}

void Actor::setDeathEffect( Event *ev )
{
	_deathEffect = ev->GetString( 1 );
}

void Actor::DeathShrinkEvent(	Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_DEATHSHRINK, true );
	}

void Actor::DeathSinkEvent( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_DEATHSINK, true );
	}

void Actor::StaySolidEvent( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_STAYSOLID, true );
	}

void Actor::Suicide( Event *ev )
	{
	Event *event;
	qboolean use_last_mod;

	health = 0;

	if ( ev->NumArgs() > 0 )
		use_last_mod = ev->GetBoolean( 1 );
	else
		use_last_mod = false;

	if ( !use_last_mod )
		means_of_death = MOD_SUICIDE;

	event = new Event( EV_Killed );
	event->AddEntity( this );
	event->AddInteger( 0 );
	event->AddEntity( this );
	event->AddInteger( MOD_SUICIDE );
	ProcessEvent( event );
	}

void Actor::SetDeathSize( Event *ev	)
	{
   Vector death_min;
	Vector death_max;
	trace_t trace;

	death_min = ev->GetVector( 1 );
	death_max = ev->GetVector( 2 );

	// Make sure actor will not be stuck if we change the bounding box

	trace = G_Trace( origin, death_min, death_max, origin, this, edict->clipmask, false, "Actor::SetDeathSize" );

	if ( !trace.startsolid )
		{
		setSize( death_min, death_max );
		return;
		}

	// Try again, calculate a smaller death bounding box

	death_min = (death_min + mins) * .5f;
	death_max = (death_max + maxs) * .5f;

	trace = G_Trace( origin, death_min, death_max, origin, this, edict->clipmask, false, "Actor::SetDeathSize2" );

	if ( !trace.startsolid )
		setSize( death_min, death_max );
	}

void Actor::FadeEvent( Event *ev	)
	{
	SetActorFlag( ACTOR_FLAG_FADING_OUT, true );

	if ( GetActorFlag( ACTOR_FLAG_DEATHFADE ) )
		{
		ProcessEvent( EV_ForceAlpha );
		ProcessEvent( EV_Fade );
		}
	else if ( GetActorFlag( ACTOR_FLAG_DEATHSHRINK ) )
      ProcessEvent( EV_FadeOut );
	else if ( GetActorFlag( ACTOR_FLAG_DEATHSINK ) )
		ProcessEvent( EV_DeathSinkStart );
	else if ( _deathEffect.length() > 0 )
	{
		Event *newEvent;

		newEvent = new Event( EV_DisplayEffect );
		newEvent->AddString( _deathEffect );
		ProcessEvent( newEvent );

		PostEvent( EV_Remove, 5.0f );
	}
	else
		SetActorFlag( ACTOR_FLAG_FADING_OUT, false );
	}

//***********************************************************************************************
//
// Movement functions
//
//***********************************************************************************************

void Actor::SimplePathfinding( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_SIMPLE_PATHFINDING, true );
	}

void Actor::SetCanWalkOnOthers( Event *ev )
   {
   SetActorFlag( ACTOR_FLAG_CAN_WALK_ON_OTHERS, true );
   }

void Actor::SetFeetWidth( Event *ev )
   {
   feet_width = ev->GetFloat( 1 );
   }

void Actor::ForwardSpeedEvent( Event *ev )
   {
   movementSubsystem->setForwardSpeed( ev->GetFloat( 1 ) );
   }

void Actor::SwimEvent( Event *ev )
   {
   flags &= ~FL_FLY;
   flags |= FL_SWIM;
   }

void Actor::FlyEvent( Event *ev )
   {
	if ( ev->NumArgs() == 0 )
		{
		// Turn flying on
		flags &= ~FL_SWIM;
		flags |= FL_FLY;		
		}
	else
		{
		if ( ev->GetBoolean( 1 ) )
			{
			// Turn flying on
			flags &= ~FL_SWIM;
			flags |= FL_FLY;			
			}
		else
			{
			// Turn flying off
			flags &= ~FL_FLY;
			}
		}
   }

void Actor::NotLandEvent( Event *ev )
   {
   flags &= FL_SWIM | FL_FLY;
   }

void Actor::Push( Event *ev )
	{
	movementSubsystem->Push(ev->GetVector( 1 ) );
	}

void Actor::Push(const Vector &dir)
   {
   movementSubsystem->Push(dir );
   }

void Actor::Pushable( Event *ev )
	{
	bool flag;

	if ( ev->NumArgs() )
		flag = ev->GetBoolean( 1 );
	else
		flag = true;	

	SetActorFlag( ACTOR_FLAG_PUSHABLE, flag );
	}

//***********************************************************************************************
//
// Debug functions
//
//***********************************************************************************************

void Actor::ShowInfo(void)
{
	gi.Printf( "\nEntity #   : %d\n", entnum );
	gi.Printf( "Class ID   : %s\n", getClassID() );
	gi.Printf( "Classname  : %s\n", getClassname() );
	gi.Printf( "Name       : %s\n", name.c_str() );

	if ( part_name.length() > 0 )
		gi.Printf( "Part name  : %s\n", part_name.c_str() );

	gi.Printf( "\n" );


	gi.Printf( "Targetname : %s\n", TargetName() );
	gi.Printf( "Origin     : ( %f, %f, %f )\n", origin.x, origin.y, origin.z );
	gi.Printf( "Bounds     : Mins( %.2f, %.2f, %.2f ) Maxs( %.2f, %.2f, %.2f )\n", mins.x, mins.y, mins.z, maxs.x, maxs.y, maxs.z );

	gi.Printf( "\n" );

	
	if ( behavior )
      gi.Printf( "Behavior   : %s\n", behavior->getClassname() );
   else
      gi.Printf( "Behavior   : NULL -- was '%s'\n", currentBehavior.c_str() );

	if ( headBehavior )
		gi.Printf( "Head Behavior   : %s\n", headBehavior->getClassname() );
	else
      gi.Printf( "Head Behavior   : NULL -- was '%s'\n", currentHeadBehavior.c_str() );

	if ( eyeBehavior )
		gi.Printf( "Eye Behavior   : %s\n", eyeBehavior->getClassname() );
	else
      gi.Printf( "Eye Behavior   : NULL -- was '%s'\n", currentEyeBehavior.c_str() );

	if ( torsoBehavior )
		gi.Printf( "Torso Behavior   : %s\n", torsoBehavior->getClassname() );
	else
      gi.Printf( "Torso Behavior   : NULL -- was '%s'\n", currentTorsoBehavior.c_str() );

	if ( currentState )
      gi.Printf( "State   : %s\n", currentState->getName() );
	else
		gi.Printf( "State   : NONE\n" );

	if ( GetActorFlag( ACTOR_FLAG_AI_ON ) )
		gi.Printf( "AI is ON\n" );
	else
		gi.Printf( "AI is OFF\n" );

	if ( sensoryPerception )
		{
      sensoryPerception->ShowInfo();
		}

	if ( isThinkOn() )
		gi.Printf( "Think is ON\n" );
	else
		gi.Printf( "Think is OFF\n" );

	if ( mode == ACTOR_MODE_IDLE )
		gi.Printf( "Mode : IDLE\n" );
	else if ( mode == ACTOR_MODE_AI )
		gi.Printf( "Mode : AI\n" );
	else if ( mode == ACTOR_MODE_SCRIPT )
		gi.Printf( "Mode : SCRIPT\n" );
	else if ( mode == ACTOR_MODE_TALK )
		gi.Printf( "Mode : TALK\n" );

	gi.Printf( "\n" );

   gi.Printf( "Actortype  : %d\n", actortype );

   gi.Printf( "Model      : %s\n", model.c_str() );
   gi.Printf( "Anim       : %s\n", animname.c_str() );
   gi.Printf( "Health     : %f\n", health );

   gi.Printf( "\ncurrentEnemy: " );
   
		// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( currentEnemy )
      {
      gi.Printf( "%d : '%s'\n", currentEnemy->entnum, currentEnemy->targetname.c_str() );
      }
   else
      {
      gi.Printf( "None\n" );
      }

   gi.Printf( "actortype: %d\n", actortype );

	switch( deadflag )
		{
		case DEAD_NO :
			gi.Printf( "deadflag: NO\n" );
			break;
		case DEAD_DYING :
			gi.Printf( "deadflag: DYING\n" );
			break;
		case DEAD_DEAD :
			gi.Printf( "deadflag: DEAD\n" );
			break;
		case DEAD_RESPAWNABLE :
			gi.Printf( "deadflag: RESPAWNABLE\n" );
			break;

		}

   gi.Printf( "\n" );
   if ( behavior )
      {
      gi.Printf( "Behavior Info:\n" );
      gi.Printf( "Game time: %f\n", level.time );
      behavior->ShowInfo( *this );
      gi.Printf( "\n" );
      }

	if ( headBehavior )
		{
      gi.Printf( "Head Behavior Info:\n" );
      gi.Printf( "Game time: %f\n", level.time );
      headBehavior->ShowInfo( *this );
      gi.Printf( "\n" );
		}

	if ( eyeBehavior )
		{
		gi.Printf( "Eye Behavior Info:\n" );
		gi.Printf( "Game time: %f\n", level.time );
		eyeBehavior->ShowInfo( *this );
		gi.Printf( "\n" );
		}
   
	if ( torsoBehavior )
		{
		gi.Printf( "Torso Behavior Info:\n" );
		gi.Printf( "Game time: %f\n", level.time );
		torsoBehavior->ShowInfo( *this );
		gi.Printf( "\n" );
		}

}

//***********************************************************************************************
//
// Stimuli functions
//
//***********************************************************************************************

void Actor::TurnAIOn(Event *ev)
	{
   TurnAIOn();
	}

void Actor::TurnAIOn( void	)
	{
	if ( GetActorFlag( ACTOR_FLAG_AI_ON ) )
		return;

	SetActorFlag( ACTOR_FLAG_AI_ON, true );
	
	if ( sensoryPerception )
		sensoryPerception->RespondTo( STIMULI_ALL, true );

   EndMode(); 
   mode = ACTOR_MODE_AI;
   Wakeup();
	
	}

void Actor::TurnAIOff( Event *ev	)
	{
   TurnAIOff();
	}

void Actor::TurnAIOff( void )
	{
	SetActorFlag( ACTOR_FLAG_AI_ON, false );
	if ( sensoryPerception )
		sensoryPerception->RespondTo( STIMULI_NONE, true );

	if ( mode == ACTOR_MODE_AI )
		{
		// Ai is currently on, get out of AI mode
		//gi.WDPrintf( "Forcing an actor (#%d, %s) out of AI mode, this can be dangerous.\n", entnum, name.c_str() );
		enemyManager->SetCurrentEnemy( NULL );
		enemyManager->LockOnCurrentEnemy( false );
		EndMode();
		}
	}



void Actor::ActivateAI( void )
	{
	if ( !statemap && !fuzzyEngine && !masterstatemap)
		return;
	
	last_time_active = level.time;
	
	if ( (mode  == ACTOR_MODE_AI) || mode == ACTOR_MODE_TALK )
		return;

	StartMode( ACTOR_MODE_AI );
   
   if ( fuzzyEngine )
      SetState( "START" );

	if ( sensoryPerception )
		sensoryPerception->RespondTo(STIMULI_ALL , true );
	
	if (activate_thread.length() )
		RunThread(activate_thread);
	}

void Actor::SetIdleThread( Event *ev )
	{
	idle_thread = ev->GetString( 1 );
	}

//***********************************************************************************************
//
// Targeting functions
//
//***********************************************************************************************

void AI_SenseEnemies	( void )
	{
	Actor    *actor;
	Player	 *player;

	player = GetPlayer( 0 );
	
	// process the list in reverse order in case SleepList is changed
	for( int i = SleepList.NumObjects(); i > 0; i-- )
		{
		actor = SleepList.ObjectAt( i );

		/*
		//First Check if the player is in PVS -- If so we want to wake up anyway
		//Assuming, of course, the scriptor did not turn the AI off explicitly
		if ( player )
			{
			if ( actor->GetActorFlag(ACTOR_FLAG_AI_ON) && gi.inPVS( actor->centroid , player->centroid ) )
				{
				actor->Wakeup();
				actor->ActivateAI();
				}
			}
		*/

		if ( actor )
			actor->sensoryPerception->SenseEnemies();
		}

	}

//*********************************************************************************************
//
// GetPlayer
//
//*********************************************************************************************

Player *GetPlayer( int index )
	{
	gentity_t   *ed;
	
	if( index > game.maxclients )
		return 0;

	ed = &g_entities[ index ];

	if ( !ed->inuse || !ed->entity )
		return 0;
	
	return ( Player * )g_entities[index].entity;

	}

