/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from entity.cpp (Entity Event definitions and CLASS_DECLARATION)

#include "_pch_cpp.h"
#include "entity.h"
#include "worldspawn.h"
#include "scriptmaster.h"
#include "sentient.h"
#include "specialfx.h"
#include "misc.h"
#include "object.h"
#include "player.h"
#include "weaputils.h"
#include "soundman.h"
#include "earthquake.h"
#include <qcommon/qfiles.h>
#include <qcommon/gameplaymanager.h>

// Player events
Event EV_ClientMove
	(
	"client_move",
   EV_DEFAULT,
	NULL,
	NULL,
	"The movement packet from the client is processed by this event."
	);
Event EV_ClientEndFrame
	(
	"client_endframe",
	EV_DEFAULT,
	NULL,
	NULL,
	"Called at the end of each frame for each client."
	);

// Generic entity events
Event EV_Classname
	(
	"classname" ,
	EV_TIKIONLY,
	"s",
	"nameOfClass",
	"Determines what class to use for this entity,\n"
	"this is pre-processed from the BSP at the start\n"
	"of the level."
	);
Event EV_SpawnFlags
	(
	"spawnflags",
	EV_CODEONLY,
	"i",
	"flags",
	"spawnflags from the BSP, these are set inside the editor"
	);
Event EV_SetTeam
	(
	"team",
	EV_DEFAULT,
	"s",
	"moveTeam",
	"used to make multiple entities move together."
	);
Event EV_Trigger
	(
	"trigger",
	EV_SCRIPTONLY,
	"s",
	"name",
	"Trigger the specified target or entity."
	);
Event EV_Activate
	(
	"doActivate",
	EV_DEFAULT,
	"e",
	"activatingEntity",
	"General trigger event for all entities"
	);
Event EV_Use
	(
	"doUse",
	EV_DEFAULT,
	"e",
	"activatingEntity",
	"sent to entity when it is used by another entity"
	);

Event EV_FadeNoRemove
	(
	"fade",
	EV_DEFAULT,
	"F[0,]F[0,1]",
	"fadetime target_alpha",
	"Fade the entity's alpha, reducing it by 0.03\n"
	"every FRAMETIME, until it has faded out, does not remove the entity"
	);

Event EV_FadeOut
	(
	"_fadeout",
	EV_CODEONLY,
	NULL,
	NULL,
	"Fade the entity's alpha and scale out, reducing it by 0.03\n"
	"every FRAMETIME, until it has faded out, removes the entity\n"
   "Once the entity has been completely faded, the entity is removed."
	);

Event EV_Fade
	(
	"fadeout",
	EV_DEFAULT,
	"F[0,]F[0,1]",
	"fadetime target_alpha",
	"Fade the entity's alpha and scale out, reducing it by 0.03\n"
	"every FRAMETIME, until it has faded out. If fadetime or\n"
   "target_alpha are defined, they will override the defaults.\n"
   "Once the entity has been completely faded, the entity is removed."
	);
Event EV_FadeIn
	(
	"fadein",
	EV_DEFAULT,
   "F[0,]F[0,1]",
   "fadetime target_alpha",
	"Fade the entity's alpha and scale in, increasing it by 0.03\n"
	"every FRAMETIME, until it has faded completely in to 1.0.\n"
   "If fadetime or target_alpha are defined, they will override\n"
   "the default values."
	);
 Event EV_Killed
	(
	"killed",
	EV_DEFAULT,
	"efei",
	"attacker damage inflictor meansofdeath",
	"event which is sent to an entity once it as been killed"
	);
Event EV_GotKill
	(
	"gotkill" ,
	EV_DEFAULT,
	"eieib",
	"victim damage inflictor meansofdeath gib",
	"event sent to attacker when an entity dies"
	);
Event EV_Pain
	(
	"pain",
	EV_DEFAULT,
	"iei",
	"damage attacker meansofdeath",
	"used to inflict pain to an entity"
	);
Event EV_Damage
	(
	"_damage",
	EV_CODEONLY,
	"feevvviii",
	"damage inflictor attacker position direction normal knockback damageflags meansofdeath",
	"general damage event used by all entities"
	);
Event EV_Stun
	(
	"_stun",
	EV_CODEONLY,
	"f",
	"time",
	"Stun this entity for the specified time"
	);
Event EV_Kill
	(
	"kill",
	EV_CONSOLE,
	NULL,
	NULL,
	"console based command to kill yourself if stuck."
	);
Event EV_Gib
	(
	"gib",
	EV_DEFAULT,
	"iIFS",
	"number power scale gibmodel",
	"causes entity to spawn a number of gibs"
	);
Event EV_Hurt
	(
	"hurt",
	EV_DEFAULT,
	"fSV",
	"damage means_of_death direction",
	"Inflicts damage if the entity is damageable.  If the number of damage\n"
	"points specified in the command argument is greater or equal than the\n"
	"entity's current health, it will be killed or destroyed."
	);

Event EV_TakeDamage
	(
	"takedamage",
	EV_DEFAULT,
	NULL,
	NULL,
	"makes entity take damage."
	);
Event EV_NoDamage
	(
	"nodamage",
	EV_DEFAULT,
	NULL,
	NULL,
	"entity does not take damage."
	);

Event EV_Stationary
	(
	"stationary",
	EV_DEFAULT,
	NULL,
	NULL,
	"entity does not move, causes no physics to be run on it."
	);

// Physics events
Event EV_MoveDone
	(
	"movedone",
	EV_DEFAULT,
	"e",
	"finishedEntity",
	"Sent to commanding thread when done with move ."
	);
Event EV_Touch
	(
	"doTouch",
	EV_DEFAULT,
	"e",
	"touchingEntity",
	"sent to entity when touched for the first time."
	);
Event EV_Contact
	(
	"inContactWithEntity",
	EV_DEFAULT,
	"e",
	"entityWrapper",
	"sent to an entity that is in contact with specified entity."
	);
Event EV_LostContact
	(
	"lostContactWithEntity",
	EV_DEFAULT,
	"e",
	"entityNoLongerInContact",
	"sent to an entity no longer in contact with specified entity."
	);
Event EV_Blocked
	(
	"doBlocked",
	EV_DEFAULT,
	"e",
	"obstacle",
	"sent to entity when blocked."
	);
Event EV_UseBoundingBox
	(
	"usebbox",
	EV_DEFAULT,
	NULL,
	NULL,
	"do not perform perfect collision, use bounding box instead."
	);
Event EV_Gravity
	(
	"gravity",
	EV_DEFAULT,
	"f",
	"gravityValue",
	"Change the gravity on this entity"
	);
Event EV_Stop
	(
	"stopped",
	EV_DEFAULT,
	NULL,
	NULL,
	"sent when entity has stopped bouncing for MOVETYPE_TOSS."
	);
Event EV_SetFullTrace
	(
	"fulltrace",
	EV_DEFAULT,
	"b",
	"on_or_off",
	"Turns fulltrace physics movement on or off for this entity."
	);

Event EV_ProcessInitCommands
	(
	"processinit",
	EV_CODEONLY,
	"i",
	"modelIndex",
	"process the init section of this entity, this is an internal command,\n"
	"it is not meant to be called from script."
	);
Event EV_Attach
	(
	"attach",
	EV_DEFAULT,
	"esIVV",
	"parent tagname use_angles offset angles_offset",
	"attach this entity to the parent's legs tag called tagname"
	);
Event EV_AttachModel
	(
	"attachmodel",
	EV_DEFAULT,
	"ssFSBFFFFVV",
	"modelname tagname scale targetname detach_at_death removetime fadeintime fadeoutdelay fadetime offset angles_offset",
	"attach a entity with modelname to this entity to tag called tagname.\n"
	"scale           - scale of attached entities\n"
	"targetname      - targetname for attached entities\n"
	"detach_at_death - when entity dies, should this model be detached.\n"
	"removetime      - when the entity should be removed, if not specified, never.\n"
   "fadeintime      - time to fade the model in over.\n"
   "fadeoutdelay    - time to wait until we fade the attached model out\n"
   "fadeoutspeed    - time the model fades out over\n"
	"offset		     - vector offset for the model from the specified tag\n"
	"angles_offset   - angles offset for the model from the specified tag"
	);
Event EV_RemoveAttachedModel
	(
	"removeattachedmodel",
	EV_DEFAULT,
	"sFS",
	"tagname fadetime modelname",
	"Removes the model attached to this entity at the specified tag."
	);
Event EV_RemoveAttachedModelByTargetname
(
	"removeAttachedModelByTargetname",
	EV_DEFAULT,
	"s",
	"targetname",
	"Removes all models that are attached to this entity with the specified targetname."
);
Event EV_Detach
	(
	"detach",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"detach this entity from its parent."
	);

Event EV_IncreaseShotCount
   (
	"increaseshotcount",
	EV_DEFAULT,
	NULL,
	NULL,
	"boosts the shotsFired on this entity's parent if it is an actor"
	);

// script stuff
Event EV_Model
	(
	"model",
	EV_DEFAULT,
	"s", 
	"modelName",
	"set the model to modelName."
	);
Event EV_Hide
	(
	"hide",
	EV_DEFAULT,
	NULL,
	NULL,
	"hide the entity, opposite of show."
	);
Event EV_Show
	(
	"show",
	EV_DEFAULT,
	NULL,
	NULL,
	"show the entity, opposite of hide."
	);
Event EV_BecomeSolid
	(
	"solid",
	EV_DEFAULT,
	NULL,
	NULL,
	"make solid."
	);
Event EV_BecomeNonSolid
	(
	"notsolid",
	EV_DEFAULT,
	NULL,
	NULL,
	"make non-solid."
	);
Event EV_Ghost
	(
	"ghost",
	EV_DEFAULT,
	NULL,
	NULL,
	"make non-solid but still send to client regardless of hide status."
	);
Event EV_TouchTriggers
	(
	"touchtriggers",
	EV_DEFAULT,
   "B",
   "touch_triggers_bool",
   "Sets whether the entity should touch triggers or not"
	);
Event EV_Sound
	(
	"playsound",
	EV_DEFAULT,
	"sIFS",
	"soundName channel volume min_distance",
	"play a sound coming from this entity.\n"
	"default channel, CHAN_BODY."
	);
Event EV_StopSound
	(
	"stopsound",
	EV_DEFAULT,
	"I",
	"channel",
	"stop the current sound on the specified channel.\n"
	"default channel, CHAN_BODY."
	);
Event EV_Bind
	(
	"bind",
	EV_DEFAULT,
	"e",
	"parent",
	"bind this entity to the specified entity."
	);
Event EV_Unbind
	(
	"unbind",
	EV_DEFAULT,
	NULL,
	NULL,
	"unbind this entity."
	);
Event EV_JoinTeam
	(
	"joinTeam",
	EV_DEFAULT,
	"e",
	"teamMember",
	"join a bind team."
	);
Event EV_QuitTeam
	(
	"quitTeam",
	EV_DEFAULT,
	NULL,
	NULL,
	"quit the current bind team"
	);
Event EV_SetHealth
   (
   "health",
   EV_CHEAT | EV_TIKIONLY,
   "i",
   "newHealth",
   "set the health of the entity to newHealth"
   );
Event EV_GetHealth
   (
   "gethealth",
   EV_CHEAT | EV_SCRIPTONLY,
   "@f",
   "currentHealth",
   "Gets the health of the entity"
   );
Event EV_SetMaxHealth
	(
	"maxhealth",
	EV_CHEAT,
	"i",
	"newMaxHealth",
	"set the max_health of the entity to newMaxHealth"
	);
Event EV_SetScale
   (
   "scale",
   EV_DEFAULT,
   "f",
   "newScale",
   "set the scale of the entity"
   );
Event EV_SetRandomScale
   (
   "randomScale",
   EV_DEFAULT,
   "fd",
   "minScale maxScale",
   "Set the scale of the entity randomly between minScale and maxScale"
   );
Event EV_SetSize
   (
   "setsize",
   EV_DEFAULT,
   "vv",
   "mins maxs",
   "Set the bounding box of the entity to mins and maxs."
   );
Event EV_GetMins
	(
	"getmins",
	EV_SCRIPTONLY,
	"@v",
	"returnval",
	"Returns the minimum extent of the bounding box"
	);
Event EV_GetMaxs
	(
	"getmaxs",
	EV_SCRIPTONLY,
	"@v",
	"returnval",
	"Returns the maximum extent of the bounding box"
	);
Event EV_SetMins
   (
   "_setmins",
   EV_CODEONLY,
   "v",
   "mins",
   "Set the mins of the bounding box of the entity to mins."
   );
Event EV_SetMaxs
   (
   "_setmaxs",
   EV_CODEONLY,
   "v",
   "maxs",
   "Set the maxs of the bounding box of the entity to maxs."
   );
Event EV_SetAlpha
   (
   "alpha",
   EV_DEFAULT,
   "f",
   "newAlpha",
   "Set the alpha of the entity to alpha."
   );
Event EV_SetOrigin
   (
   "origin",
   EV_SCRIPTONLY,
   "v",
   "newOrigin",
   "Set the origin of the entity to newOrigin."
   );
Event EV_SetOriginEveryFrame
	(
	"setorigineveryframe",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sets the origin every frame ( for bound objects )"
	);

Event EV_GetOrigin
   (
   "getorigin",
   EV_CHEAT | EV_SCRIPTONLY,
   "@v",
   "returnval",
   "Gets the origin of the entity."
   );
Event EV_SetTargetName
   (
   "targetname",
   EV_SCRIPTONLY,
   "s",
   "targetName",
   "set the targetname of the entity to targetName."
   );
Event EV_GetTargetName
   (
   "getTargetName",
   EV_SCRIPTONLY,
   "@s",
   "targetName",
   "Gets the targetname of the entity with the leading $."
   );
Event EV_GetRawTargetName
   (
   "getRawTargetName",
   EV_SCRIPTONLY,
   "@s",
   "rawTargetName",
   "Gets the targetname of the entity without the leading $."
   );
Event EV_SetTarget
   (
   "target",
   EV_DEFAULT,
   "s",
   "targetname_to_target",
   "target another entity with targetname_to_target."
   );
Event EV_GetTarget
   (
   "getTarget",
   EV_SCRIPTONLY,
   "@sB",
   "name_of_current_target wantsPrefix",
   "Returns the name of the current target."
   );

Event EV_GetTargetEntity
	(
	"gettargetentity",
	EV_SCRIPTONLY,
	"@e",
	"NULL",
	"Returns the current target entity"
	);

Event EV_SetKillTarget
   (
   "killtarget",
   EV_DEFAULT,
   "s",
   "targetName",
   "when dying kill entities with this targetName."
   );
Event EV_GetModelName
	(
	"getmodelname",
	EV_SCRIPTONLY,
	"@s",
	"modelname",
	"Retrieves the model name of the entity"
	);
Event EV_SetAngles
   (
   "angles",
   EV_SCRIPTONLY,
   "v[0,360][0,360][0,360]",
   "newAngles",
   "set the angles of the entity to newAngles."
   );
Event EV_GetAngles
	(
	"getangles",
	EV_SCRIPTONLY,
	"@v",
	"angle_vector",
	"Retrieves the entity's angles"
	);
Event EV_SetAngle
   (
   "angle",
   EV_DEFAULT,
   "f",
   "newAngle",
   "set the angles of the entity using just one value.\n"
   "Sets the yaw of the entity or an up and down\n"
   "direction if newAngle is [0-359] or -1 or -2"
   );
Event EV_RegisterAlias
   (
   "alias",
   EV_CACHE,
   "ssSSSSSS",
   "alias realname parameter1 parameter2 parameter3 parameter4 parameter5 paramater6",
   "create an alias for the given realname\n"
   "Valid parameters are as follows:\n"
   "global - all instances act as one\n"
   "stop - once used, don't use again\n"
   "timeout [seconds] - once used wait [seconds] until using again\n"
   "maxuse [times] - can only be used [times] times.\n"
   "weight [weight] - random weighting"
   );
Event EV_RegisterAliasAndCache
   (
   "aliascache",
   EV_CACHE,
   "ssSSSSSS",
   "alias realname parameter1 parameter2 parameter3 parameter4 parameter5 paramater6",
   "create an alias for the given realname and cache the resource\n"
   "Valid parameters are as follows:\n"
   "global - all instances act as one\n"
   "stop - once used, don't use again\n"
   "timeout [seconds] - once used wait [seconds] until using again\n"
   "maxuse [times] - can only be used [times] times.\n"
   "weight [weight] - random weighting"
   );
Event EV_Cache
   (
   "cache",
   EV_CACHE,
   "s",
   "resourceName",
   "pre-cache the given resource."
   );
Event EV_AutoCache
   (
   "autocache",
   EV_CACHE | EV_TIKIONLY,
   "s",
   "resourceName",
   "pre-cache the given resource."
   );
Event EV_SetMass
   (
   "mass",
   EV_TIKIONLY,
   "i",
   "massAmount",
   "set the mass of this entity."
   );

Event EV_LoopSound
   (
   "loopsound",
   EV_DEFAULT,
   "sFS",
   "soundName volume minimum_distance",
   "play a looped-sound with a certain volume and minimum_distance\n"
   "which is attached to the current entity."
   );
Event EV_StopLoopSound
   (
   "stoploopsound",
   EV_DEFAULT,
   NULL,
   NULL,
   "Stop the looped-sound on this entity."
   );

Event EV_SurfaceModelEvent
   (
   "surface",
   EV_DEFAULT,
   "sSSSSSS",
   "surfaceName parameter1 parameter2 parameter3 parameter4 parameter5 parameter6",
   "change a legs surface parameter for the given surface.\n"
   "+ sets the flag, - clears the flag\n"
   "Valid surface commands are:\n"
   "skin1 - set the skin1 offset bit\n"
   "skin2 - set the skin2 offset bit\n"
   "nodraw - don't draw this surface"
   );


Event EV_SetAnimOnAttachedModel
   (
	"attachanim",
	EV_DEFAULT,
	"ss",
	"anim_name tag_name",
	"sets the anim on an attached entity at the specified tag"
	);

Event EV_SetCinematicAnim
	(
	"setcinematicanim",
	EV_DEFAULT,
	"s",
	"anim_name",
	"sets a cinematic anim on an entity"
	);

Event EV_CinematicAnimDone
	(
	"cinematicanimdone",
	EV_CODEONLY,
	NULL,
	NULL,
	"Called when an entity's cinematic animation is done, "
	"it is not meant to be called from script."
	);

Event EV_SetEntityExplosionModel
   (
   "setentityexplosionmodel",
	EV_DEFAULT,
	"s",
	"model_name",
	"sets this entitys explosion model which is used in selfDetonate"
	);

// AI sound events
Event EV_BroadcastSound
   (
   "soundevent",
   EV_DEFAULT,
   "FS",
   "soundRadius soundtype",
   "Let the AI know that this entity made a sound,\n"
   "radius determines how far the sound reaches."
   );
Event EV_HeardSound
   (
   "heardsound",
   EV_DEFAULT,
   "evi",
   "noisyEntity noisyLocation soundtype",
   "sent to entities when another makes a sound, not for script use\n"
   );

// Conditionals
Event EV_IfSkill
   (
   "ifskill",
   EV_DEFAULT,
   "isSSSSS",
   "skillLevel command argument1 argument2 argument3 argument4 argument5",
   "if the current skill level is skillLevel than execute command"
   );

// Lighting
Event EV_SetLight
   (
   "light",
   EV_DEFAULT,
   "ffff",
   "color_red color_green color_blue radius",
   "Create a dynmaic light on this entity."
   );

Event EV_LightOn
   (
   "lightOn",
   EV_DEFAULT,
   NULL,
   NULL,
   "Turn the configured dynmaic light on this entity on."
   );
Event EV_LightOff
   (
   "lightOff",
   EV_DEFAULT,
   NULL,
   NULL,
   "Turn the configured dynamic light on this entity off."
   );
Event EV_LightStyle
   (
   "lightStyle",
   EV_DEFAULT,
   "i",
   "lightStyleIndex",
   "What light style to use for this dynamic light on this entity."
   );
Event EV_LightRed
   (
   "lightRed",
   EV_DEFAULT,
   "f",
   "red",
   "Set the red component of the dynmaic light on this entity."
   );
Event EV_LightGreen
   (
   "lightGreen",
   EV_DEFAULT,
   "f",
   "green",
   "Set the green component of the dynmaic light on this entity."
   );
Event EV_LightBlue
   (
   "lightBlue",
   EV_DEFAULT,
   "f",
   "blue",
   "Set the blue component of the dynmaic light on this entity."
   );
Event EV_LightRadius
   (
   "lightRadius",
   EV_DEFAULT,
   "f",
   "radius",
   "Set the radius of the dynmaic light on this entity."
   );

// Entity flag specific
Event EV_EntityFlags
   (
   "flags",
   EV_DEFAULT,
   "SSSSSS",
   "parameter1 parameter2 parameter3 parameter4 parameter5 parameter6",
   "Change the current entity flags.\n"
   "Valid flags are as follows:\n"
   "+ sets a flag, - clears a flag\n"
   "blood - should it bleed\n"
   "explode - should it explode when dead\n"
   "die_gibs - should it spawn gibs when dead\n"
   "god - makes the entity invincible\n"
	"notarget - makes the entity notarget\n"
   );
Event EV_EntityRenderEffects
   (
   "rendereffects",
   EV_DEFAULT,
   "SSSSSS",
   "parameter1 parameter2 parameter3 parameter4 parameter5 parameter6",
   "Change the current render effects flags.\n"
   "Valid flags are as follows:\n"
   "+ sets a flag, - clears a flag\n"
   "dontdraw - send the entity to the client, but don't draw\n"
   "betterlighting - do sphere based vertex lighting on the entity\n"
   "lensflare - add a lens glow to the entity at its origin\n"
   "viewlensflare - add a view dependent lens glow to the entity at its origin\n"
   "lightoffset - use the dynamic color values as a light offset to the model\n"
   "skyorigin - this entity is the portal sky origin\n"
   "minlight - this entity always has some lighting on it\n"
   "fullbright - this entity is always fully lit\n"
   "additivedynamiclight - the dynamic light should have an additive effect\n"
   "lightstyledynamiclight - the dynamic light uses a light style, use the\n"
   "depthhack - this entity is drawn with depth hack on\n"
   "'lightstyle' command to set the index of the light style to be used"

   );
Event EV_EntityEffects
   (
   "effects",
   EV_DEFAULT,
   "SSSSSS",
   "parameter1 parameter2 parameter3 parameter4 parameter5 parameter6",
   "Change the current entity effects flags.\n"
   "Valid flags are as follows:\n"
   "+ sets a flag, - clears a flag\n"
   "everyframe - process commands every time entity is rendered"
   );
Event EV_EntitySVFlags
   (
   "svflags",
   EV_DEFAULT,
   "SSSSSS",
   "parameter1 parameter2 parameter3 parameter4 parameter5 parameter6",
   "Change the current server flags.\n"
   "Valid flags are as follows:\n"
   "+ sets a flag, - clears a flag\n"
   "broadcast - always send this entity to the client"
   );

// Special Effects
Event EV_Censor
   (
   "censor",
   EV_TIKIONLY,
   NULL,
   NULL,
   "used to ban certain contact when in parentmode\n"
   );
Event EV_Explosion
   (
   "explosionattack",
   EV_DEFAULT,
   "sS",
   "explosionModel tagName",
   "Spawn an explosion optionally from a specific tag"
   );
Event EV_DoRadiusDamage
	(
	"doradiusdamage",
	EV_DEFAULT,
	"fsffBF",
	"damage meansofdeath radius knockback constant_damage repeat_time",
	"calls RadiusDamage() using the entity information and owner"
	);
Event EV_SelfDetonate
   (
	"selfdetonate",
	EV_DEFAULT,
	NULL,
	NULL,
	"spawns and explosion and removes this entity"
	);

Event EV_ShaderEvent
   (
   "shader",
   EV_DEFAULT,
   "sfF",
   "shaderCommand argument1 argument2",
   "change a specific shader parameter for the entity.\n"
   "Valid shader commands are:\n"
   "translation [trans_x] [trans_y] - change the texture translation\n"
   "offset [offset_x] [offset_y] - change the texture offset\n"
   "rotation [rot_speed] - change the texture rotation speed\n"
   "frame [frame_num] - change the animated texture frame\n"
   "wavebase [base] - change the base parameter of the wave function\n"
   "waveamp [amp] - change the amp parameter of the wave function\n"
   "wavebase [phase] - change the phase parameter of the wave function\n"
   "wavefreq [freq] - change the frequency parameter of the wave function\n"
   );

Event EV_ScriptShaderEvent
   (
   "scriptshader",
   EV_DEFAULT,
   "sfF",
   "shaderCommand argument1 argument2",
   "alias for shader command, change a specific shader parameter for the entity.\n"
   "Valid shader commands are:\n"
   "translation [trans_x] [trans_y] - change the texture translation\n"
   "offset [offset_x] [offset_y] - change the texture offset\n"
   "rotation [rot_speed] - change the texture rotation speed\n"
   "frame [frame_num] - change the animated texture frame\n"
   "wavebase [base] - change the base parameter of the wave function\n"
   "waveamp [amp] - change the amp parameter of the wave function\n"
   "wavebase [phase] - change the phase parameter of the wave function\n"
   "wavefreq [freq] - change the frequency parameter of the wave function\n"
   );

Event EV_KillAttach
   (
   "killattach",
   EV_DEFAULT,
   NULL,
   NULL,
   "kill all the attached entities."
   );
Event EV_DropToFloor
	(
	"droptofloor",
	EV_CODEONLY,
	"F",
	"maxRange",
	"drops the entity to the ground, if maxRange is not specified 8192 is used."
	);
Event EV_AddToSoundManager
	(
	"_addtosoundmanager",
	EV_CODEONLY,
	NULL,
	NULL,
	"adds the current entity to the sound manager."
	);
Event EV_SetControllerAngles
	(
	"setcontrollerangles",
	EV_CODEONLY,
	"iv",
	"num angles",
	"Sets the control angles for the specified bone."
	);
Event EV_DeathSinkStart
	(
	"deathsinkstart",
	EV_CODEONLY,
	NULL,
	NULL,
	"Makes the entity sink into the ground and then get removed (this starts it)."
	);
Event EV_DeathSink
	(
	"deathsinkeachframe",
	EV_CODEONLY,
	NULL,
	NULL,
	"Makes the entity sink into the ground and then get removed (this gets called each frame)."
	);
Event EV_DamageType
	(
	"damage_type",
	EV_DEFAULT,
	"s",
   "meansofdeathstring",
	"Set the type of damage that this entity can take"
	);
Event EV_LookAtMe
	(
	"lookatme",
	EV_DEFAULT,
	NULL,
   NULL,
	"Makes the player look at this object if close."
	);
Event EV_ProjectilesCanStickToMe
	(
	"projectilecansticktome",
	EV_DEFAULT,
	"b",
	"can_stick",
	"Bool that determines whether projectiles stick in this entity."
	);
Event EV_DetachAllChildren
	(
	"detachallchildren",
	EV_SCRIPTONLY,
	NULL,
   NULL,
	"Detach all the children from the entity."
	);
Event EV_Morph
	(
	"morph",
	EV_DEFAULT,
	"sFFB",
   "morph_target_name final_percent morph_time return_to_zero",
	"Morphs to the specified morph target"
	);
Event EV_Unmorph
	(
	"unmorph",
	EV_DEFAULT,
	"s",
   "morph_target_name",
	"Unmorphs the specified morph target"
	);
Event EV_MorphControl
	(
	"morphcontrol",
	EV_CODEONLY,
	NULL,
   NULL,
	"Does all of the morph work each frame"
	);

Event EV_SetObjectProgram
   (
   "setobjectprogram",
	EV_DEFAULT,
	"s",
	"program",
	"sets this objects program"
	);

Event EV_ExecuteObjectProgram
   (
   "executeobjectprogram",
	EV_DEFAULT,
	"f",
	"time",
	"executes this objects program at the specified time"
	);

Event EV_ProjectileAtk
	(
	"projectileattack",
	EV_DEFAULT,
	"sS",
	"projectile_name tag_name",
	"Launches a projectile"
	);
Event EV_ProjectileAttackPoint
	(
	"projectileattackpoint",
	EV_DEFAULT,
	"svFF",
	"projectileName targetPosition trajectoryAngle lifespan",
	"Launches a projectile at the named entity"
	);
Event EV_ProjectileAttackEntity
	(
	"projectileattackentity",
	EV_DEFAULT,
	"ssFF",
	"projectileName entityName trajectoryAngle lifespan",
	"Launches a projectile at the named entity"
	);
Event EV_ProjectileAttackFromTag
	(
	"projectileattackfromtag",
	EV_DEFAULT,
	"ssFF",
	"projectileName tagName speed lifespan",
	"Launches a projectile from the named tag"
	);
Event EV_ProjectileAttackFromPoint
	(
	"projectileattackfrompoint",
	EV_DEFAULT,
	"svvFF",
	"projectileName position direction speed lifespan",
	"Launches a projectile from the desired location"
	);
Event EV_TraceAtk
   (
   "traceattack",
	EV_DEFAULT,
	"ffSFS",
	"damage range means_of_death knockback tag_name",
	"Does a trace attack"
	);

Event EV_Contents
(
	"contents",
	EV_DEFAULT,
	"sSSSSS",
	"ct1 ct2 ct3 ct4 ct5 ct6",
	"The content type of the entity"
);
Event EV_Mask
(
	"mask",
	EV_DEFAULT,
	"sSSSSS",
	"mask1 mask2 mask3 mask4 mask5 mask6",
	"Sets the mask of the entity.  Masks can either be real masks or contents.  A +before the"
	"mask adds it, a - removes it, and nothing sets it"
);

Event EV_DisplayEffect
	(
	"displayeffect",
	EV_DEFAULT,
	"sS",
	"effect_type effect_name",
	"Displays the named effect."
	);

Event EV_ForceAlpha
	(
	"forcealpha",
	EV_DEFAULT,
	"B",
	"bool",
	"Sets whether or not alpha is forced"
	);

Event EV_SpawnEffect
	(
	"spawneffect",
	EV_DEFAULT,
	"ssF",
	"modelName tagName removeTime",
	"Spawns the effect at the specified tag"
	);

Event EV_CreateEarthquake
   (
   "earthquake",
   EV_DEFAULT,
   "ffF",
   "magnitude duration distance",
   "Creates an earthquake"
   );

Event EV_SetFloatVar
	( 
	"setfloatvar",
	EV_DEFAULT,
	"sf",
	"variable_name float_value",
	"Sets a level, game, or entity variable."
	);
Event EV_SetVectorVar
	( 
	"setvectorvar",
	EV_DEFAULT,
	"sv",
	"variable_name vector_value",
	"Sets a level, game, or entity variable."
	);
Event EV_SetStringVar
	( 
	"setstringvar",
	EV_DEFAULT,
	"ss",
	"variable_name string_value",
	"Sets a level, game, or entity variable."
	);
Event EV_DoesVarExist
	( 
	"doesVarExist",
	EV_SCRIPTONLY,
	"@fs",
	"float_value variable_name",
	"Returns whether or not a variable exists."
	);
Event EV_GetFloatVar
	( 
	"getfloatvar",
	EV_SCRIPTONLY,
	"@fs",
	"float_value variable_name",
	"Gets a level, game, or entity variable."
	);
Event EV_RemoveVariable
	(
	"removevar",
	EV_SCRIPTONLY,
	"s",
	"variable_name",
	"Removes a level, game, or entity variable and frees any memory used by it"
	);
Event EV_GetVectorVar
	( 
	"getvectorvar",
	EV_SCRIPTONLY,
	"@vs",
	"vector_value variable_name",
	"Gets a level, game, or entity variable."
	);
Event EV_GetStringVar
	( 
	"getstringvar",
	EV_SCRIPTONLY,
	"@ss",
	"string_value variable_name",
	"Gets a level, game, or entity variable."
	);

Event EV_SetUserVar1
	( 
	"uservar1",
	EV_DEFAULT,
	"s",
	"string_value",
	"Sets an entity variable."
	);
Event EV_SetUserVar2
	( 
	"uservar2",
	EV_DEFAULT,
	"s",
	"string_value",
	"Sets an entity variable."
	);
Event EV_SetUserVar3
	( 
	"uservar3",
	EV_DEFAULT,
	"s",
	"string_value",
	"Sets an entity variable."
	);
Event EV_SetUserVar4
	( 
	"uservar4",
	EV_DEFAULT,
	"s",
	"string_value",
	"Sets an entity variable."
	);

Event EV_AffectingViewMode
	( 
	"viewmode",
	EV_DEFAULT,
	"s",
	"viewModeName",
	"Specifies that this entity uses the specified view mode."
	);

// These are events that may come from tiki files
Event EV_TikiNote
	( 
	"note",
	EV_DEFAULT,
	"s",
	"note",
	"This is a comment"
	);
Event EV_TikiTodo
	( 
	"todo",
	EV_DEFAULT,
	"s",
	"todo",
	"This is an item that needs to be done"
	);

Event EV_SetGroupID
	(
	"setgroupid",
	EV_DEFAULT,
	"i",
	"groupID",
	"Sets the groupID of this entity"
	);

Event EV_Multiplayer
	(
	"multiplayer",
	EV_DEFAULT,
	"sSSSSS",
	"realEventName parm1 parm2 parm3 parm4 parm5",
	"Sends off a real event only if this is a multiplayer game"
	);

Event EV_DamageModifier
	(
	"damagemodifier",
	EV_DEFAULT,
	"ssfFFF",
	"modifiertype value multiplier chance minpain maxpain",
	"Add a damage modifier to this entities list\n"
	"  modifiertypes are:\n"
	"  tikiname, name, group, actortype, targetname, damagetype"
	);

Event EV_SetMoveType
	(
	"setmovetype",
	EV_DEFAULT,
	"s",
	"movetype",
	"Sets the move type of this entity\n"
	" Valid types are: \n"
	" none , stationary , noclip , push , stop\n"
	" walk , step , fly , toss , flymissile\n"
	" bounce, slider, rope , gib , vehicle"
	);

Event EV_HelperNodeCommand
	(
	"helpernodecommand",
	EV_CODEONLY,
	"s",
	"commandtype",
	"Command from a helper node"
	);

Event EV_UseDataAnim
	(
	"useanim",
	EV_DEFAULT,
	"s",
	"animname",
	"Animation for the player to play when this entity is used."
	);

Event EV_UseDataType
	(
	"usetype",
	EV_DEFAULT,
	"s",
	"usetype",
	"Use type (widget name) for the use icon"
	);

Event EV_UseDataThread
	(
	"usethread",
	EV_DEFAULT,
	"s",
	"threadname",
	"Thread to call when this entity is used."
	);

Event EV_UseData
	(
	"usedata",
	EV_DEFAULT,
	"sss",
	"animname usetype threadname",
	"Sets data for this usuable entity."
	);

Event EV_UseMaxDist
	(
	"usemaxdist",
	EV_DEFAULT,
	"f",
	"maxdist",
	"Sets maximum distance this entity can be used."
	);

Event EV_UseCount
	(
	"usecount",
	EV_DEFAULT,
	"i",
	"count",
	"Sets the number of times this entity can be used."
	);

Event EV_SetArchetype
	(
	"archetype",
	EV_DEFAULT,
	"s",
	"archetype",
	"Sets the archetype name for this entity"
	);

Event EV_SetMissionObjective
	(
	"missionobjective",
	EV_DEFAULT,
	"b",
	"missionobjective",
	"Sets the mission objective flag"
	);

Event EV_SetGameplayHealth
	(
	"gdb_sethealth",
	EV_DEFAULT,
	"s",
	"healthstr",
	"Sets the gameplay version of health with keywords."
	);

Event EV_SetGameplayDamage
	(
	"gdb_setdamage",
	EV_DEFAULT,
	"s",
	"damagestr",
	"Sets the gameplay version of damage with keywords."
	);

Event EV_ProcessGameplayData
	(
	"processgameplaydata",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Causes any subclass of entity to process any specific gameplay related data."
	);

Event EV_GetVelocity
	(
	"getvelocity",
	EV_SCRIPTONLY,
	"@v",
	"NULL",
	"Returns the Velocity"
	);

Event EV_SetVelocity
	(
	"setvelocity",
	EV_SCRIPTONLY,
	"v",
	"velocity",
	"Sets the Velocity"
	);
Event EV_WatchOffset
	(
	"watchoffset",
	EV_DEFAULT,
	"v",
	"offset",
	"Sets the entity's watch offset."
	);

Event EV_StartStasis
(
	"startStasis",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the entity go into stasis mode"
);
Event EV_StopStasis
(
	"stopStasis",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the entity stop its stasis mode"
);

Event EV_SetTargetPos
(
	"settargetposition",
	EV_DEFAULT,
	"s",
	"targetbone",
	"Sets the Target Position Bone"
);

Event EV_AddHealthOverTime
	(
	"addHealthOverTime",
	EV_DEFAULT,
	"ff",
	"healthToAdd timeToAdd",
	"Specifies how much and howlong to add health."
	);
Event EV_SimplePlayDialog
	(
	"simplePlayDialog",
	EV_DEFAULT,
	"sFF",
	"sound_file volume min_dist",
	"Plays a dialog without all the special features the actors' have."
	);
Event EV_Warp
(
	"warp",
	EV_CHEAT,
	"v",
	"position",
	"Warps the entity to the specified position."
);
Event EV_TraceHitsEntity
(
	"traceHitsEntity",
	EV_SCRIPTONLY,
	"sfe",
	"tagName length entityToCheck",
	"Does a trace to check to see if it hits this entity\n."
	"Use this very rarely or a programmer will kill you!"
);

Event EV_SetCustomShader
(
	"setcustomshader",
	EV_DEFAULT,
	"s",
	"shader_name",
	"Sets Custom Shader FX on Entity"
);
Event EV_ClearCustomShader
(
	"clearcustomshader",
	EV_DEFAULT,
	"s",
	"shader_name",
	"Clears Custom Shader FX on Entity"
);
Event EV_SetCustomEmitter
(
	"setCustomEmitter",
	EV_DEFAULT,
	"s",
	"emitterName",
	"Sets up a custom emitter for this entity."
);
Event EV_ClearCustomEmitter
(
	"clearCustomEmitter",
	EV_DEFAULT,
	"s",
	"emitterName",
	"Clears the custom emitter for this Entity"
);

Event EV_IsWithinDistanceOf
(
	"iswithindistanceof",
	EV_DEFAULT,
	"@fef",
	"returnvalue targetEntity distance",
	"returns 1.0 if this entity is within the specified distance of the target entity return 0.0 if it is not"
);
Event EV_NetworkDetail
(
	"networkDetail",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Sets this entity as detail that doesn't get sent across the network of set as low bandwidth by the client"
);

CLASS_DECLARATION( Listener, Entity, NULL )
	{
		{ &EV_DamageModifier,				&Entity::AddDamageModifier },
		{ &EV_TikiNote,				        &Entity::TikiNote },
		{ &EV_TikiTodo,				        &Entity::TikiTodo },
		{ &EV_Damage,				        &Entity::DamageEvent },
		{ &EV_DamageType,			        &Entity::DamageType },
		{ &EV_Kill,							&Entity::Kill },
		{ &EV_FadeNoRemove,  				&Entity::FadeNoRemove },
		{ &EV_FadeOut,				        &Entity::FadeOut },
		{ &EV_FadeIn,  						&Entity::FadeIn },
		{ &EV_Fade,				            &Entity::Fade },
		{ &EV_Hide,					        &Entity::EventHideModel },
		{ &EV_Show,					        &Entity::EventShowModel },
		{ &EV_BecomeSolid,					&Entity::BecomeSolid },
		{ &EV_BecomeNonSolid,				&Entity::BecomeNonSolid },
		{ &EV_Ghost,						&Entity::Ghost },
		{ &EV_TouchTriggers,	            &Entity::TouchTriggersEvent },
		{ &EV_Sound,				        &Entity::Sound },
		{ &EV_StopSound,			        &Entity::StopSound },
		{ &EV_SetHealth,			        &Entity::SetHealth },
		{ &EV_GetHealth,			        &Entity::GetHealth },
		{ &EV_SetMaxHealth,					&Entity::SetMaxHealth	},
		{ &EV_SetSize,				        &Entity::SetSize },
		{ &EV_SetMins,				        &Entity::SetMins },
		{ &EV_SetMaxs,				        &Entity::SetMaxs },
		{ &EV_GetMins,						&Entity::GetMins },
		{ &EV_GetMaxs,						&Entity::GetMaxs },
		{ &EV_SetScale,						&Entity::SetScale },
		{ &EV_SetRandomScale,				&Entity::setRandomScale },
		{ &EV_SetAlpha,						&Entity::SetAlpha },
		{ &EV_SetOrigin,			        &Entity::SetOrigin },
		{ &EV_GetOrigin,			        &Entity::GetOrigin },
		{ &EV_SetTargetName,		        &Entity::SetTargetName },
		{ &EV_GetTargetName,		        &Entity::GetTargetName },
		{ &EV_GetRawTargetName,				&Entity::GetRawTargetName },
		{ &EV_SetTarget,			        &Entity::SetTarget },
		{ &EV_GetTarget,					&Entity::getTarget },
		{ &EV_GetTargetEntity,				&Entity::GetTargetEntity	},
		{ &EV_SetKillTarget,		        &Entity::SetKillTarget },
		{ &EV_GetModelName,					&Entity::GetModelName	},
		{ &EV_SetAngles,			        &Entity::SetAngles },
		{&EV_GetAngles,						&Entity::GetAngles },
		{ &EV_SetAngle,						&Entity::SetAngleEvent },
		{ &EV_SetMass,						&Entity::SetMassEvent },
		{ &EV_SetFullTrace,					&Entity::SetFullTraceEvent },
		{ &EV_RegisterAlias,	            &Entity::RegisterAlias },
		{ &EV_RegisterAliasAndCache,		&Entity::RegisterAliasAndCache },
		{ &EV_Cache,						&Entity::Cache },
		{ &EV_AutoCache,					&Entity::Cache },
		{ &EV_LoopSound,					&Entity::LoopSound },
		{ &EV_StopLoopSound,				&Entity::StopLoopSound },
		{ &EV_Model,				        &Entity::SetModelEvent },
		{ &EV_SetLight,						&Entity::SetLight },
		{ &EV_LightOn,				        &Entity::LightOn },
		{ &EV_LightOff,						&Entity::LightOff },
		{ &EV_LightRed,						&Entity::LightRed },
		{ &EV_LightGreen,		            &Entity::LightGreen },
		{ &EV_LightBlue,		            &Entity::LightBlue },
		{ &EV_LightRadius,					&Entity::LightRadius },
		{ &EV_LightStyle,					&Entity::LightStyle },
		{ &EV_EntityFlags,					&Entity::Flags },
		{ &EV_EntityEffects,				&Entity::Effects },
		{ &EV_EntitySVFlags,	            &Entity::SVFlags },
		{ &EV_EntityRenderEffects,			&Entity::RenderEffects },
		{ &EV_BroadcastSound,				&Entity::BroadcastSound },
		{ &EV_SurfaceModelEvent,			&Entity::SurfaceModelEvent },
		{ &EV_ProcessInitCommands,			&Entity::ProcessInitCommandsEvent },
		{ &EV_Attach,						&Entity::AttachEvent },
		{ &EV_AttachModel,					&Entity::AttachModelEvent },
		{ &EV_RemoveAttachedModel,			&Entity::RemoveAttachedModelEvent },
		{ &EV_RemoveAttachedModelByTargetname,			&Entity::removeAttachedModelByTargetname },
		{ &EV_Detach,						&Entity::DetachEvent },
		{ &EV_IncreaseShotCount,			&Entity::IncreaseShotCount		},
		{ &EV_TakeDamage,					&Entity::TakeDamageEvent },
		{ &EV_NoDamage,						&Entity::NoDamageEvent },
		{ &EV_Gravity,						&Entity::Gravity },
		{ &EV_UseBoundingBox,				&Entity::UseBoundingBoxEvent },
		{ &EV_Hurt,							&Entity::HurtEvent },
		{ &EV_IfSkill,						&Entity::IfSkillEvent },
		{ &EV_Classname,					&Entity::ClassnameEvent },
		{ &EV_SpawnFlags,					&Entity::SpawnFlagsEvent },
		{ &EV_SetTeam,						&Entity::SetTeamEvent },
		{ &EV_Trigger,						&Entity::TriggerEvent },
		{ &EV_Censor,						&Entity::Censor },
		{ &EV_Stationary,					&Entity::StationaryEvent },
		{ &EV_Explosion,					&Entity::Explosion },
		{ &EV_ShaderEvent,					&Entity::Shader },
		{ &EV_ScriptShaderEvent,			&Entity::Shader },
		{ &EV_KillAttach,					&Entity::KillAttach },
		{ &EV_DropToFloor,					&Entity::DropToFloorEvent },
		{ &EV_Bind,				         	&Entity::BindEvent },
		{ &EV_Unbind,				        &Entity::EventUnbind },
		{ &EV_JoinTeam,         			&Entity::JoinTeam },
		{ &EV_QuitTeam,						&Entity::EventQuitTeam },
		{ &EV_AddToSoundManager,			&Entity::AddToSoundManager },
		{ &EV_SetControllerAngles,			&Entity::SetControllerAngles },
		{ &EV_DeathSinkStart,				&Entity::DeathSinkStart },
		{ &EV_DeathSink,					&Entity::DeathSink },
		{ &EV_LookAtMe,						&Entity::LookAtMe },
		{ &EV_ProjectilesCanStickToMe,		&Entity::ProjectilesCanStickToMe },

		{ &EV_DetachAllChildren,			&Entity::DetachAllChildren },
		{ &EV_Morph,						&Entity::MorphEvent },
		{ &EV_Unmorph,						&Entity::UnmorphEvent },
		{ &EV_MorphControl,					&Entity::MorphControl },
		{ &EV_SetCinematicAnim,				&Entity::SetCinematicAnim },
		{ &EV_CinematicAnimDone,			&Entity::CinematicAnimDone },
		{ &EV_SetAnimOnAttachedModel,		&Entity::SetAnimOnAttachedModel		},
		{ &EV_SetEntityExplosionModel,		&Entity::SetEntityExplosionModel		},
		{ &EV_SetObjectProgram,				&Entity::SetObjectProgram		},		
		{ &EV_ExecuteObjectProgram,			&Entity::ExecuteProgram },
		{ &EV_DoRadiusDamage,				&Entity::DoRadiusDamage },
		{ &EV_SelfDetonate,					&Entity::SelfDetonate		},

		{ &EV_Anim,							&Entity::PassToAnimate },
		{ &EV_SetFrame,						&Entity::PassToAnimate },
		{ &EV_StopAnimating,				&Entity::PassToAnimate },
		{ &EV_Torso_StopAnimating,			&Entity::PassToAnimate },
		{ &EV_NewAnim,						&Entity::PassToAnimate },

		{ &EV_ProjectileAtk,				&Entity::ProjectileAtk },
		{ &EV_ProjectileAttackPoint,		&Entity::ProjectileAttackPoint },
		{ &EV_ProjectileAttackEntity,		&Entity::ProjectileAttackEntity },
		{ &EV_ProjectileAttackFromTag,		&Entity::ProjectileAttackFromTag },
		{ &EV_ProjectileAttackFromPoint,	&Entity::ProjectileAttackFromPoint },

		{ &EV_TraceAtk,						&Entity::TraceAtk },
		{ &EV_Contents,						&Entity::Contents },
		{ &EV_Mask,							&Entity::setMask },

		{ &EV_DisplayEffect,				&Entity::DisplayEffect },

		{ &EV_ForceAlpha,					&Entity::ForceAlpha },
		{ &EV_SpawnEffect,					&Entity::SpawnEffect },

		{ &EV_CreateEarthquake,				&Entity::CreateEarthquake },

		{ &EV_SetFloatVar,					&Entity::SetFloatVar },
		{ &EV_SetVectorVar,					&Entity::SetVectorVar },
		{ &EV_SetStringVar,					&Entity::SetStringVar },

		{ &EV_DoesVarExist,					&Entity::doesVarExist },
		{ &EV_RemoveVariable,				&Entity::RemoveVariable },

		{ &EV_GetFloatVar,					&Entity::GetFloatVar },
		{ &EV_GetVectorVar,					&Entity::GetVectorVar },
		{ &EV_GetStringVar,					&Entity::GetStringVar },

		{ &EV_SetUserVar1,					&Entity::SetUserVar1 },
		{ &EV_SetUserVar2,					&Entity::SetUserVar2 },
		{ &EV_SetUserVar3,					&Entity::SetUserVar3 },
		{ &EV_SetUserVar4,					&Entity::SetUserVar4 },

		{ &EV_AffectingViewMode,			&Entity::affectingViewMode },
		{ &EV_SetGroupID,                   &Entity::SetGroupID	},

		{ &EV_Multiplayer,                  &Entity::MultiplayerEvent	},
		{ &EV_SetMoveType,					&Entity::setMoveType			},

		{ &EV_UseDataAnim,					&Entity::useDataAnim			},
		{ &EV_UseDataType,					&Entity::useDataType			},
		{ &EV_UseDataThread,				&Entity::useDataThread		},
		{ &EV_UseData,						&Entity::useDataEvent		},
		{ &EV_UseMaxDist,					&Entity::useDataMaxDist		},
		{ &EV_UseCount,						&Entity::useDataCount		},

		{ &EV_SetArchetype,					&Entity::setArchetype		},
		{ &EV_SetMissionObjective,			&Entity::setMissionObjective },
		{ &EV_SetGameplayHealth,			&Entity::setGameplayHealth   },
		{ &EV_GetVelocity,					&Entity::GetVelocity		},
		{ &EV_SetVelocity,					&Entity::SetVelocity		},
		{ &EV_WatchOffset,					&Entity::SetWatchOffset	},

		{ &EV_StartStasis,					&Entity::startStasis },
		{ &EV_StopStasis,					&Entity::stopStasis },

		{ &EV_SetTargetPos,					&Entity::setTargetPos	},

		{ &EV_AddHealthOverTime,			&Entity::addHealthOverTime },
		{ &EV_SimplePlayDialog,				&Entity::simplePlayDialog },

		{ &EV_Warp,							&Entity::warp },
		{ &EV_TraceHitsEntity,				&Entity::traceHitsEntity },
		{ &EV_SetOriginEveryFrame,			&Entity::setOriginEveryFrame },		

		{ &EV_SetCustomShader,				&Entity::setCustomShader	},
		{ &EV_ClearCustomShader,			&Entity::clearCustomShader },

		{ &EV_SetCustomEmitter,				&Entity::setCustomEmitter },
		{ &EV_ClearCustomEmitter,			&Entity::clearCustomEmitter },
		{ &EV_IsWithinDistanceOf,			&Entity::isWithinDistanceOf },

		{ &EV_NetworkDetail,				&Entity::setNetworkDetail },
	
		{ NULL, NULL }
	};

void Entity::ClassnameEvent
	(
	Event *ev
   )

   {
	Q_strncpyz( edict->entname, ev->GetString( 1 ), sizeof( edict->entname ) );
	}

void Entity::SpawnFlagsEvent
	(
	Event *ev
   )

   {
	// spawning variables
	spawnflags = ev->GetInteger( 1 );
   if ( spawnflags & SPAWNFLAG_DETAIL )
		{
      edict->s.renderfx |= RF_DETAIL;
		}
	}

void Entity::SetTarget
	(
	const char *text
	)

	{
   if ( text )
		{
      target = text;
		}
	else
		{
		target = "";
		}
	}

void Entity::SetTargetName
	(
	const char *text
	)

	{
   if ( targetname.length() && world )
      {
      world->RemoveTargetEntity( targetname, this );
      }

   if ( text )
		{
      if ( text[ 0 ] == '$' )
         text++;
      targetname = text;
		}
	else
		{
		targetname = "";
		}

   if ( targetname.length() && world )
		{
      //
      // make sure we don't re-targetname the world entity
      //
      if (
            ( this != world ) ||
            ( targetname == str( "world" ) )
         )
         {
         world->AddTargetEntity( targetname, this );
         }
      else
         {
			error( "SetTargetName", "World was re-targeted with targetname %s\n", targetname.c_str() );

         // this is bad
         //assert( 0 );
         //gi.WDPrintf( "world was re-targeted with targetname %s\n", targetname.c_str() );
         //targetname = "world";
         }

		}
	}

void Entity::SetKillTarget
	(
	const char *text
	)

	{
   if ( text )
		{
      killtarget = text;
		}
	else
		{
		killtarget = "";
		}
	}

void Entity::SetMassEvent
	(
	Event *ev
	)

	{
   mass = ev->GetInteger( 1 );
	}

void Entity::BecomeSolid
	(
	Event *
	)

	{
	if ( ( model.length() ) && ( ( model[ 0 ] == '*' ) || ( strstr( model.c_str(), ".bsp" ) ) ) )
		{
		setSolidType( SOLID_BSP );
		}
	else
		{
		setSolidType( SOLID_BBOX );
		}
	}

void Entity::BecomeNonSolid
	(
	Event *
	)

	{
	setSolidType( SOLID_NOT );
	}

void Entity::setRandomScale( Event *ev )
{
	float minScale;
	float maxScale;

	minScale = ev->GetFloat( 1 );
	maxScale = ev->GetFloat( 2 );

	setScale( G_Random( maxScale - minScale ) + minScale );
}

void Entity::SetTargetName
	(
	Event *ev
	)

	{
	SetTargetName( ev->GetString( 1 ) );
	}

//----------------------------------------------------------------
// Name:			GetRawTargetName
// Class:			Entity
//
// Description:		Gets the targetname of the entity without the leading $
//
// Parameters:		None
//
// Returns:			str targetname (through ev)		- the targetname of the entity
//----------------------------------------------------------------

void Entity::GetRawTargetName
	(
	Event *ev
	)

	{
	ev->ReturnString( targetname );
	}

//----------------------------------------------------------------
// Name:			GetTargetName
// Class:			Entity
//
// Description:		Gets the targetname of the entity with the leading $
//
// Parameters:		None
//
// Returns:			str targetname (through ev)		- the targetname of the entity
//----------------------------------------------------------------

void Entity::GetTargetName
	(
	Event *ev
	)

	{
	str nameToReturn;

	nameToReturn = "$";
	nameToReturn += targetname;

	ev->ReturnString( nameToReturn );
	}

void Entity::SetTarget
	(
	Event *ev
	)

	{
	SetTarget( ev->GetString( 1 ) );
	}

void Entity::getTarget( Event *ev )
{
	str nameToReturn;
	bool wantsPrefix;

	if ( ev->NumArgs() > 0 )
		wantsPrefix = ev->GetBoolean( 1 );
	else
		wantsPrefix = false;

	if ( wantsPrefix )
	{
		nameToReturn = "$";
	}

	nameToReturn += target;

	ev->ReturnString( nameToReturn );
}

//--------------------------------------------------------------
// Name:		GetTargetEntity()
// Class:		Entity
//	
// Description:	Returns the Entity of the target 
//
// Parameters:	Event *ev
//
// Returns:		None ( Entity, though, through the event )
//--------------------------------------------------------------
void Entity::GetTargetEntity( Event *ev )
{
	TargetList *tlist	 = world->GetTargetList( target, false );
   
	if ( tlist )
		{
		 ev->ReturnEntity( tlist->GetNextEntity( NULL ) );
		}
	else
		{
		ev->ReturnEntity( NULL );
		}	
}


void Entity::SetKillTarget
	(
	Event *ev
	)

	{
	SetKillTarget( ev->GetString( 1 ) );
	}

//-----------------------------------------------------
//
// Name:		GetModelName
// Class:		Entity
//
// Description:	Retrieves the model name
//
// Parameters:	event - the event to request the model name
//
// Returns:		None
//-----------------------------------------------------
void Entity::GetModelName(Event* ev)
{
	ev->ReturnString(model.c_str());
}



//===============================================================
// Name:		SetFullTraceEvent
// Class:		Entity
//
// Description: Sets the fulltrace flag.  This flag is used by
//				G_PushMove to determine if the object needs a
//				fulltrace or not.  Default for flag is false.
// 
// Parameters:	Event* -- first argument is boolean
//
// Returns:		None
// 
//===============================================================
void Entity::SetFullTraceEvent
(
	Event *ev
)
{
	_fulltrace = ev->GetBoolean( 1 );
}

void Entity::UseBoundingBoxEvent
   (
   Event *
   )
   {
	edict->svflags |= SVF_USEBBOX;
   }

void Entity::IfSkillEvent
	(
	Event *ev
	)

	{
   float skilllevel;

	skilllevel = ev->GetFloat( 1 );

   if ( skill->value == skilllevel )
      {
	   int			argc;
	   int			numargs;
      Event       *event;
	   int			i;

	   numargs = ev->NumArgs();
	   argc = numargs - 2 + 1;

      event = new Event( ev->GetToken( 2 ) );

	   for( i = 1; i < argc; i++ )
		   {
         event->AddToken( ev->GetToken( 2 + i ) );
		   }
      ProcessEvent( event );
		}
	}

void Entity::SetAngleEvent
	(
	Event *ev
	)
	{
   Vector movedir;

   movedir = G_GetMovedir( ev->GetFloat( 1 ) );
	setAngles( movedir.toAngles() );
   }


//-----------------------------------------------------
//
// Name:		TouchTriggersEvent
// Class:		Entity
//
// Description:	Specifies the entity can touch triggers by setting
//				the touch triggers flag.
//
// Parameters:	ev - the event that specifies whether to turn
//				touch triggers on or off. If no param is specified, 
//				touchtriggers is true.
//
// Returns:		None
//-----------------------------------------------------
void Entity::TouchTriggersEvent(Event *ev)
{
	if ( ( ev->NumArgs() == 0 ) || ( ev->GetBoolean( 1 ) == true ) )
	{
		flags |= FL_TOUCH_TRIGGERS;
		turnThinkOn();
	}
	else
	{
		flags &= ~FL_TOUCH_TRIGGERS;
	}

}
