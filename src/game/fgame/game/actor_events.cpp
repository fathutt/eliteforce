/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from actor.cpp (Actor Event definitions)

#include "_pch_cpp.h"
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
