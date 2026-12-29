/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from weapon.cpp (Weapon Event definitions, CLASS_DECLARATION and property setters)

#include "_pch_cpp.h"
#include "entity.h"
#include "item.h"
#include "weapon.h"
#include "scriptmaster.h"
#include "sentient.h"
#include "misc.h"
#include "specialfx.h"
#include "actor.h"
#include "weaputils.h"
#include "player.h"
#include "decals.h"
#include "gameplaymanager.h"
#include "sim_local.h"

Event EV_Weapon_Shoot
(
	"shoot",
	EV_DEFAULT,
	"S",
	"mode",
	"Shoot the weapon"
 );
Event EV_Weapon_DoneRaising
(
	"ready",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Signals the end of the ready animation so the weapon can be used"
 );
Event EV_Weapon_DoneAnimating
(
	"weapon_done_animate",
	EV_CODEONLY,
	NULL,
	NULL,
	"Signals the end of the ready animation so the weapon can be used"
);
Event EV_Weapon_DoneFiring
(
	"donefiring",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Signals the end of the fire animation"
);
Event EV_Weapon_Idle
(
	"idle",
	EV_DEFAULT,
	NULL,
	NULL,
	"Puts the weapon into an idle state"
);
Event	EV_Weapon_SecondaryUse
(
	"secondaryuse",
	EV_DEFAULT,
	NULL,
	NULL,
	"Puts the weapon into its secondary mode of operation"
);
Event EV_Weapon_DoneReloading
(
	"donereloading",
	EV_CODEONLY,
	NULL,
	NULL,
	"Signals the end of the reload animation"
);
Event EV_Weapon_DoneReloadingBurst
(
	"doneReloadingBurst",
	EV_CODEONLY,
	NULL,
	NULL,
	"Signals the end of the reload animation for a burst"
);
Event EV_Weapon_SetAmmoClipSize
(
	"clipsize",
	EV_TIKIONLY,
	"i",
	"ammoClipSize",
	"Set the amount of rounds a clip of the weapon holds"
);
Event EV_Weapon_SetAmmoInClip
(
	"ammo_in_clip",
	EV_TIKIONLY,
	"i",
	"ammoInClip",
	"Set the amount of ammo in the clip"
);
Event EV_Weapon_ProcessModelCommands
(
	"process_mdl_cmds",
	EV_CODEONLY,
	NULL,
	NULL,
	"Forces a processing of the init commands for the model"
);
Event EV_Weapon_SetMaxRange
(
	"maxrange",
	EV_TIKIONLY,
	"f",
	"maxRange",
	"Set the maximum range of a weapon so the AI knows how to use it"
);
Event EV_Weapon_SetMinRange
(
	"minrange",
	EV_TIKIONLY,
	"f",
	"minRange",
	"Set the minimum range of a weapon so the AI knows how to use it"
);
Event EV_Weapon_ActionIncrement
(
	"actionincrement",
	EV_TIKIONLY,
	"i",
	"actionLevelIncrement",
	"Set the action level increment of the weapon.\n"
	"When the weapon is fired, it will raise the action level by this amount"
);
Event EV_Weapon_NotDroppable
(
	"notdroppable",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Makes a weapon not droppable"
);
Event EV_Weapon_SetAimAnim
(
	"setaimanim",
	EV_TIKIONLY,
	"si",
	"aimAnimation aimFrame",
	"Set the aim animation and frame for when a weapon fires"
);
Event EV_Weapon_SetFireType
(
	"firetype",
	EV_TIKIONLY,
	"s",
	"firingType",
	"Set the firing type of the weapon (projectile or bullet)"
);
Event EV_Weapon_SetProjectile
(
	"projectile",
	EV_TIKIONLY,
	"s",
	"projectileModel",
	"Set the model of the projectile that this weapon fires"
);
Event EV_Weapon_SetBulletDamage
(
	"bulletdamage",
	EV_TIKIONLY,
	"f",
	"bulletDamage",
	"Set the damage that the bullet causes"
);
Event EV_Weapon_SetBulletKnockback
(
	"bulletknockback",
	EV_TIKIONLY,
	"f",
	"bulletKnockback",
	"Set the knockback that the bullet causes"
);
Event EV_Weapon_SetBulletCount
(
	"bulletcount",
	EV_TIKIONLY,
	"f",
	"bulletCount",
	"Set the number of bullets this weapon shoots when fired"
);
Event EV_Weapon_SetBulletRange
(
	"bulletrange",
	EV_TIKIONLY,
	"f",
	"bulletRange",
	"Set the range of the bullets"
);
Event EV_Weapon_SetBulletSpread
(
	"bulletspread",
	EV_TIKIONLY,
	"ffFFF",
	"bulletSpreadX bulletSpreadY endSpreadX endSpreadY spreadTime",
	"Set the max spread of the bullet in the x and y axis, optionally with a different end spread and time interval"
);
Event EV_Weapon_SetRange
(
	"range",
	EV_TIKIONLY,
	"f",
	"range",
	"Set the range of the weapon"
);
Event EV_Weapon_Hand
(
	"hand",
	EV_TIKIONLY,
	"s",
	"weaponHand",
	"Set the hand the weapon can be wielded in (lefthand, righthand, both, or any)"
);
Event EV_Weapon_Mode
(
	"modeset",
	EV_TIKIONLY,
	"SSSSSSSSS",
	"arg1 arg2 arg3 arg4 arg5 arg6 arg7 arg8 arg9",
	"Set a value for a mode by passing commands through"
);
Event EV_Weapon_AmmoType
(
	"ammotype",
	EV_TIKIONLY,
	"s",
	"name",
	"Set the type of ammo this weapon uses"
);
Event EV_Weapon_StartAmmo
(
	"startammo",
	EV_TIKIONLY,
	"i",
	"amount",
	"Set the starting ammo of this weapon"
);
Event EV_Weapon_AmmoBoost
(
	"ammoBoost",
	EV_TIKIONLY,
	"i",
	"amount",
	"Set the ammo given to a sentient that picks up this weapon but already had a weapon of this type."
);
Event EV_Weapon_AmmoRequired
(
	"ammorequired",
	EV_TIKIONLY,
	"i",
	"amount",
	"Set the amount of ammo this weapon requires to fire"
);
Event EV_Weapon_MaxChargeTime
(
	"maxchargetime",
	EV_TIKIONLY,
	"i",
	"time",
	"Set the maximum time the weapon may be charged up"
);
Event EV_Weapon_GiveStartingAmmo
(
	"startingammotoowner",
	EV_CODEONLY,
	NULL,
	NULL,
	"Internal event used to give ammo to the owner of the weapon"
);
Event EV_Weapon_GiveAmmoBoost
(
	"giveAmmoBoost",
	EV_CODEONLY,
	NULL,
	NULL,
	"Internal event used to give ammo boost to the player that just picked up this weapon."
);
Event EV_Weapon_AutoAim
(
	"autoaim",
	EV_TIKIONLY,
	"FF",
	"selection_angle lockon_angle",
	"Turn on auto aiming for the weapon"
);
Event EV_Weapon_Crosshair
(
	"crosshair",
	EV_TIKIONLY,
	"b",
	"bool",
	"Turn on/off the crosshair for this weapon"
);
Event EV_Weapon_TorsoAim
(
	"torsoaim",
	EV_DEFAULT,
	"b",
	"bool",
	"Turn on/off the torsoaim for this weapon"
);
Event EV_Weapon_SetQuiet
(
	"quiet",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Makes the weapon make no noise."
);
Event EV_Weapon_SetLoopFire
(
	"loopfire",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Makes the weapon fire by looping the fire animation."
);
/*
Event EV_Weapon_FullAnimFire
(
	"fullanimfire",
	EV_DEFAULT,
	NULL,
	NULL,
	"Makes the weapon play the full fire animation even if key is released"
);
*/
Event EV_Weapon_LeftAttachToTag
(
	"leftattachtotag",
	EV_TIKIONLY,
	"s",
	"tagname",
	"Set the name of the tag to attach this to it's owner when wielded in the left hand."
);
Event EV_Weapon_RightAttachToTag
(
	"rightattachtotag",
	EV_TIKIONLY,
	"s",
	"tagname",
	"Set the name of the tag to attach this to it's owner when wielded in the right hand."
);
Event EV_Weapon_DualAttachToTag
(
	"dualattachtotag",
	EV_TIKIONLY,
	"s",
	"tagname",
	"Set the name of the tag to attach this to it's owner when wielded dual handed."
);
Event EV_Weapon_HolsterTagLeft
(
	"leftholstertag",
	EV_TIKIONLY,
	"s",
	"tagname",
	"Set the name of the tag to attach this to when the weapon is put away from the left hand."
);
Event EV_Weapon_HolsterTagRight
(
	"rightholstertag",
	EV_TIKIONLY,
	"s",
	"tagname",
	"Set the name of the tag to attach this to when the weapon is put away from the right hand."
);
Event EV_Weapon_HolsterTagDual
(
	"dualholstertag",
	EV_TIKIONLY,
	"s",
	"tagname",
	"Set the name of the tag to attach this to when the weapon is put away from dual handed"
);
Event EV_Weapon_LeftHolsterAngles
(
	"leftholsterangles",
	EV_TIKIONLY,
	"v",
	"angles",
	"Set the angles of this weapon when it's attached to the left holster"
);
Event EV_Weapon_RightHolsterAngles
(
	"rightholsterangles",
	EV_TIKIONLY,
	"v",
	"angles",
	"Set the angles of this weapon when it's attached to the right holster"
);
Event EV_Weapon_DualHolsterAngles
(
	"dualholsterangles",
	EV_TIKIONLY,
	"v",
	"angles",
	"Set the angles of this weapon when it's attached to the dual holster"
);
Event EV_Weapon_HolsterScale
(
	"holsterscale",
	EV_TIKIONLY,
	"f",
	"scale",
	"Set the scale of the weapon when it's attached to the holster"
);
Event EV_Weapon_WeildedScale
(
	"weildedScale",
	EV_TIKIONLY,
	"f",
	"scale",
	"Sets the scale of the weapon when it's weilded"
);
Event EV_Weapon_AutoPutaway
(
	"autoputaway",
	EV_TIKIONLY,
	"b",
	"bool",
	"Set the weapon to be automatically put away when out of ammo"
);
Event EV_Weapon_UseNoAmmo
(
	"usenoammo",
	EV_TIKIONLY,
	"b",
	"bool",
	"Set the weapon to be able to be used when it's out of ammo"
);
Event EV_Weapon_SetMeansOfDeath
(
	"meansofdeath",
	EV_TIKIONLY,
	"s",
	"meansOfDeath",
	"Set the meansOfDeath of the weapon."
);
Event EV_Weapon_SetWorldHitSpawn
(
	"worldhitspawn",
	EV_TIKIONLY,
	"s",
	"modelname",
	"Set a model to be spawned when the weapon strikes the world."
);
Event EV_Weapon_MakeNoise
(
	"makenoise",
	EV_TIKIONLY,
	"FB",
	"noise_radius force",
	"Makes the weapon make noise that actors can hear."
);
Event EV_Weapon_SetViewModel
(
	"weaponviewmodel",
	EV_TIKIONLY,
	"s",
	"filename",
	"Set the view model name"
);
Event EV_Weapon_DonePutaway
(
	"doneputaway",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Called when the weapon is done with it's putaway anim"
);
Event EV_Weapon_SetRegenAmmo
(
	"regenammo",
	EV_TIKIONLY,
	"ii",
	"regenamount regentime",
	"Specifics that a weapon regenerates ammo over time"
);
Event EV_Weapon_SetRegenOnlyWhenIdle
(
	"regenonlywhenidle",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Specifics that the weapon only regenerates ammo when idle, must still use regen ammo to set how much."
);
Event EV_Weapon_ChangeIdle
(
	"changeidle",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Changes the idle animation"
);
Event EV_Weapon_DrawBowStrain
(
	"drawbowstrain",
	EV_DEFAULT,
	NULL,
	NULL,
	"Starts the bow draw strain animation"
);
Event EV_Weapon_AltDrawBowStrain
(
	"altdrawbowstrain",
	EV_DEFAULT,
	NULL,
	NULL,
	"Starts the alternate bow draw strain animation"
);
Event EV_Weapon_SetAccuracy
(
	"setaccuracy",
	EV_TIKIONLY,
	"sfffff",
	"firemode stoppedac acchange walkac runac crouchac",
	"Sets the accuracy of the weapon"
);
Event EV_Weapon_SetReticuleTime
(
	"setreticuletime",
	EV_TIKIONLY,
	"f",
	"reticuletime",
	"Reticule time"
);
Event EV_Weapon_SetZoomFOV
(
	"setzoomfov",
	EV_TIKIONLY,
	"f",
	"zoomfov",
	"Zoom FOV"
);
Event EV_Weapon_IncrementZoomFOV
(
	"inczoomfov",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Increments the zoom fov"
);
Event EV_Weapon_SetZoomStage
(
	"setzoomstage",
	EV_TIKIONLY,
	"ff",
	"fov1 fov2",
	"Sets the fov stage"
);
Event EV_Weapon_SetStartZoom
(
	"setstartzoom",
	EV_TIKIONLY,
	"f",
	"startzoom",
	"Sets the start zoom fov"
);
Event EV_Weapon_SetEndZoom
(
	"setendzoom",
	EV_TIKIONLY,
	"f",
	"endzoom",
	"Sets the end zoom fov"
);
Event EV_Weapon_SetZoomTime
(
	"setzoomtime",
	EV_TIKIONLY,
	"f",
	"zoomtime",
	"Sets the time it takes to zoom from startzoom to endzoom"
);
Event EV_Weapon_SetAimType
(
	"setaim",
	EV_DEFAULT,
	"s",
	"aimtype",
	"Sets the aimtype of the weapon (changes according to player state)"
);
Event EV_Weapon_SetFireTimer
(
	"setfiretimer",
	EV_TIKIONLY,
	"sf",
	"mode mintime",
	"Specifies the minimum time between shots"
);
Event EV_Weapon_UseSameClip
(
	"usesameclip",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Specifies that ammo comes out of the same clip in all fire modes"
);
Event EV_Weapon_SetMaxModes
(
	"maxmode",
	EV_TIKIONLY,
	"s",
	"maxmode",
	"Overrides the maximum number of modes for this weapon (default is 2)"
);
Event EV_Weapon_SetSwitchMode
(
	"switchmode",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Specifies that this is a switch mode weapon (right button switches)"
);
Event	EV_Weapon_DoneSwitching
(
	"doneswitching",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Signals the end of the switching to mode animation"
);
Event	EV_Weapon_DoneSwitchToMiddle
(
	"doneswitchtomiddle",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Signals the end of the switching to 'neutral' animation"
);
Event	EV_Weapon_TargetIdle
(
	"targetidle",
	EV_CODEONLY,
	NULL,
	NULL,
	"This weapon have a specific on-target idle"
);
Event EV_Weapon_TargetIdleThink
(
	"targetidlethink",
	EV_DEFAULT,
	NULL,
	NULL,
	"Think event to check for target on target idle weapons"
);
Event EV_Weapon_SetBurstMode
(
	"burstmode",
	EV_TIKIONLY,
	"i",
	"burstcount",
	"Set this mode to be burst mode, that uses burstcount ammo"
);
Event EV_Weapon_StartFiring
(
	"startfiring",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Sets the time that the weapon starts firing (for spread computations)"
);
Event EV_Weapon_FinishedFiring
(
	"finishedfiring",
	EV_TIKIONLY,
	"i",
	"finished_firing",
	"Sets if the gun is finished firing"
);
Event EV_Weapon_Zoom
(
	"zoom",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Zooms in"
);
Event EV_Weapon_EndZoom
(
	"endZoom",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Ends the zoom"
);
Event EV_Weapon_Rezoom
(
	"rezoom",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Rezooms to the last zoom fov"
);
Event EV_Weapon_SetTargetingSkin
(
	"targetingskin",
	EV_TIKIONLY,
	"i",
	"skinNum",
	"Sets the skin number to use when targeting something"
);
Event EV_Weapon_SetShootingSkin
(
	"shootingskin",
	EV_TIKIONLY,
	"i",
	"skinNum",
	"Sets the skin number to use when shooting"
);
Event EV_Weapon_SetFullAmmoSkin
(
	"fullAmmoSkin",
	EV_TIKIONLY,
	"ii",
	"skinNum modeNum",
	"Sets the skin number to use when the weapon has full ammo"
);
Event EV_Weapon_SetMoveSpeedModifier
(
	"moveSpeedModifier",
	EV_DEFAULT,
	"f",
	"modifier",
	"Sets the move speed modifier for this weapon (when not shooting)."
);
Event EV_Weapon_SetShootingMoveSpeedModifier
(
	"shootingMoveSpeedModifier",
	EV_DEFAULT,
	"f",
	"modifier",
	"Sets the move speed modifier for this weapon while shooting."
);
Event EV_Weapon_UseActorAiming
(
	"useactoraiming",
	EV_DEFAULT,
	"B",
	"flag",
	"This weapon aims with it's tag_barrel.  Regardless of who is holding it."
);
Event EV_Weapon_ViewShake
(
	"viewShake",
	EV_DEFAULT,
	"fF",
	"viewShakeMagnitude viewShakeDuration",
	"Sets the magnitude & duration of the view shaking while firing this weapon.\n"
	"Duration defaults to .05 if not set"
);
Event EV_Weapon_AdvancedViewShake
(
	"advancedViewShake",
	EV_DEFAULT,
	"vvFB",
	"minViewShake maxViewShake viewShakeDuration override",
	"Sets the min shake vector, max shake vector, & duration of the view shaking while firing this weapon.\n"
	"Duration defaults to .05 if not set"
);
Event EV_Weapon_ClearViewShake
(
	"clearViewShake",
	EV_CODEONLY,
	NULL,
	NULL,
	"Clears the current view shake."
);
Event EV_Weapon_ReduceViewShake
(
	"reduceViewShake",
	EV_CODEONLY,
	NULL,
	NULL,
	"Reduces the current view shake."
);
Event EV_Weapon_SetPowerRating
(
	"powerrating",
	EV_DEFAULT,
	"f",
	"rating",
	"Specifies how much damage is done per second by the weapon"
);
Event EV_Weapon_SetProjectileSpeed
(
	"projectilespeed",
	EV_DEFAULT,
	"f",
	"proj_speed",
	"Specifies the speed of the projectile -- Used by AI"
);
Event EV_Weapon_SetProjectileDamage
(
	"projectiledamage",
	EV_DEFAULT,
	"f",
	"proj_damage",
	"Specifies the damage of the projectile"
);
Event EV_Weapon_SetBurstModeDelay
(
	"burstModeDelay",
	EV_DEFAULT,
	"f",
	"burstModeDelay",
	"Specifies the length of time to use between bursts (do not use this if you want to use the animation timing)"
);
Event EV_Weapon_SetArcProjectile
(
	"arcprojectile",
	EV_DEFAULT,
	"b",
	"arc_bool",
	"Specifies for actors if the projectile should arc"
);
Event EV_Weapon_SetLowArcRange
(
	"lowarcrange",
	EV_DEFAULT,
	"f",
	"range",
	"Specifies for actors the range at which to change from high trajectory to normal"
);

Event EV_Weapon_SetPlayMissSound
(
	"playmisssound",
	EV_DEFAULT,
	"b",
	"playsound",
	"Sets whether or not to play a miss sound( snd_ricochet ) at the point of impact"
);

Event EV_Weapon_NoAmmoMode
(
	"noAmmoMode",
	EV_DEFAULT,
	NULL,
	NULL,
	"Specifies that the current mode also has a no ammo mode."
);
Event EV_Weapon_NoDelay
(
	"noDelay",
	EV_DEFAULT,
	NULL,
	NULL,
	"Specifies that this mode has no delay."
);
Event EV_Weapon_PauseRegen
(
	"pauseRegen",
	EV_DEFAULT,
	NULL,
	NULL,
	"Pauses the regen of ammo for a little bit."
);
Event EV_Weapon_SetChargedModels
(
	"chargedModels",
	EV_DEFAULT,
	"i",
	"numChargedModels",
	"Sets the number of charged models there are to use."
);
Event EV_Weapon_SetControllingProjectile
(
	"controllingProjectile",
	EV_DEFAULT,
	"B",
	"bool",
	"Sets whether or not the weapon is currently controlling a projectile or not."
);
Event EV_Weapon_SetCanInterruptFiringState
(
	"canInterruptFiringState",
	EV_DEFAULT,
	"B",
	"bool",
	"Sets whether or not the weapon can be interrupted during its firing state."
);
Event EV_Weapon_StartViewShake
(
	"startViewShake",
	EV_CODEONLY,
	NULL,
	NULL,
	"Starts the weapons view shake."
);
Event EV_Weapon_SpreadAnimData
(
	"spreadAnimData",
	EV_DEFAULT,
	"if",
	"numAnims totalTime",
	"Sets up the info for spread over time using different fire anims."
);
Event EV_Weapon_MaxViewShakeChange
(
	"maxViewShakeChange",
	EV_DEFAULT,
	"f",
	"maxViewChange",
	"Sets the max view change for this weapon."
);
Event EV_Weapon_ControlParms
(
	"controlProjParms",
	EV_DEFAULT,
	"ss",
	"emitterName soundName",
	"Sets the paramaters to use when controlling a projectile."
);
Event EV_Weapon_ProjectileControlHidden
(
	"controlProjHidden",
	EV_DEFAULT,
	"b",
	"hiddenBool",
	"Sets whether or not the projectile control is currently hidden."
);

Event EV_Weapon_MeleeParms
(
	"meleeParms",
	EV_DEFAULT,
	"fff",
	"width height length",
	"Sets the parms of the melee attack."
);
Event EV_Weapon_FireOffset
(
	"fireOffset",
	EV_DEFAULT,
	"v",
	"fireOffset",
	"Sets the offset where the weapon will fire from."
);
Event EV_Weapon_AutoReload
(
	"autoReload",
	EV_DEFAULT,
	"b",
	"autoReload",
	"Specifies whether or not the weapon automatically reloads."
);
Event EV_Weapon_AllowAutoSwitch
(
	"allowAutoSwitch",
	EV_DEFAULT,
	"b",
	"allowAutoSwitch",
	"Specifies whether or not the weapon automatically switches to another weapon when it's out of ammo."
);
Event EV_Weapon_ForceReload
(
	"forceReload",
	EV_DEFAULT,
	NULL,
	NULL,
	"Forces a reload to occur."
);
Event EV_Weapon_NextSwitchTime
(
	"nextSwitchTime",
	EV_DEFAULT,
	"f",
	"time",
	"Sets the next switch time."
);
Event EV_Weapon_CyclePhaserMode
(
	"cyclephasermode",
	EV_DEFAULT,
	NULL,
	NULL,
	"Cycles the special phaser fire mode (Stun, Kill, Wide-Beam, Overload)."
);
Event EV_Weapon_Remodulate
(
	"remodulate",
	EV_DEFAULT,
	NULL,
	NULL,
	"Remodulates the weapon to the next unadapted frequency band."
);

CLASS_DECLARATION( Item, Weapon, NULL )
{
	{ &EV_Item_Pickup,							&Weapon::PickupWeapon },
	{ &EV_Weapon_DoneRaising,					&Weapon::DoneRaising },
	{ &EV_Weapon_DoneFiring,					&Weapon::DoneFiring },
	{ &EV_Weapon_DoneAnimating,					&Weapon::DoneAnimating },
	{ &EV_Weapon_Idle,							&Weapon::Idle },
	{ &EV_BroadcastSound,						&Weapon::WeaponSound },
	{ &EV_Weapon_DoneReloading,					&Weapon::DoneReloading },
	{ &EV_Weapon_DoneReloadingBurst,			&Weapon::DoneReloadingBurst },
	{ &EV_Weapon_SetAmmoClipSize,				&Weapon::SetAmmoClipSize },
	{ &EV_Weapon_SetAmmoInClip,					&Weapon::SetAmmoInClip },
	{ &EV_Weapon_ProcessModelCommands,			&Weapon::ProcessWeaponCommandsEvent },
	{ &EV_Weapon_SetMaxRange,					&Weapon::SetMaxRangeEvent },
	{ &EV_Weapon_SetMinRange,					&Weapon::SetMinRangeEvent },
	{ &EV_Weapon_ActionIncrement,				&Weapon::SetActionLevelIncrement },
	{ &EV_Weapon_NotDroppable,					&Weapon::NotDroppableEvent },
	{ &EV_Weapon_SetAimAnim,					&Weapon::SetAimAnim },
	{ &EV_Weapon_Shoot,							&Weapon::Shoot },
	{ &EV_Weapon_SetFireType,					&Weapon::SetFireType },
	{ &EV_Weapon_DonePutaway,					&Weapon::DonePutaway },
	{ &EV_Weapon_SetProjectile,					&Weapon::SetProjectile },
	{ &EV_Weapon_SetBulletDamage,				&Weapon::SetBulletDamage },
	{ &EV_Weapon_SetBulletCount,				&Weapon::SetBulletCount },
	{ &EV_Weapon_SetBulletKnockback,			&Weapon::SetBulletKnockback },
	{ &EV_Weapon_SetBulletRange,				&Weapon::SetBulletRange },
	{ &EV_Weapon_SetRange,						&Weapon::SetRange },
	{ &EV_Weapon_SetBulletSpread,				&Weapon::SetBulletSpread },
	{ &EV_Weapon_Hand,							&Weapon::SetHand },
	{ &EV_Weapon_Mode,							&Weapon::ModeSet },
	{ &EV_Weapon_AmmoType,						&Weapon::SetAmmoType },
	{ &EV_Weapon_StartAmmo,						&Weapon::SetStartAmmo },
	{ &EV_Weapon_AmmoBoost,						&Weapon::setAmmoBoost },
	{ &EV_Weapon_AmmoRequired,					&Weapon::SetAmmoRequired },
	{ &EV_Weapon_MaxChargeTime,					&Weapon::SetMaxChargeTime },
	{ &EV_Weapon_GiveStartingAmmo,				&Weapon::GiveStartingAmmo },
	{ &EV_Weapon_GiveAmmoBoost,					&Weapon::giveAmmoBoost },
	{ &EV_Weapon_AutoAim,						&Weapon::AutoAim },
	{ &EV_Weapon_Crosshair,						&Weapon::Crosshair },
	{ &EV_Weapon_TorsoAim,						&Weapon::TorsoAim },
	{ &EV_Weapon_LeftAttachToTag,				&Weapon::LeftAttachToTag },
	{ &EV_Weapon_RightAttachToTag,				&Weapon::RightAttachToTag },
	{ &EV_Weapon_DualAttachToTag,				&Weapon::DualAttachToTag },
	{ &EV_Weapon_HolsterTagLeft,				&Weapon::LeftHolsterAttachToTag },
	{ &EV_Weapon_HolsterTagRight,				&Weapon::RightHolsterAttachToTag },
	{ &EV_Weapon_HolsterTagDual,				&Weapon::DualHolsterAttachToTag },
	{ &EV_Weapon_RightHolsterAngles,			&Weapon::SetRightHolsterAngles },
	{ &EV_Weapon_LeftHolsterAngles,				&Weapon::SetLeftHolsterAngles },
	{ &EV_Weapon_DualHolsterAngles,				&Weapon::SetDualHolsterAngles },
	{ &EV_Weapon_HolsterScale,					&Weapon::SetHolsterScale },
	{ &EV_Weapon_WeildedScale,					&Weapon::setWeildedScale },
	{ &EV_Weapon_SetQuiet,						&Weapon::SetQuiet },
	{ &EV_Weapon_SetLoopFire,					&Weapon::SetLoopFire },
	//	{ &EV_Weapon_FullAnimFire,             SetFullAnimFire		},
	{ &EV_Weapon_AutoPutaway,					&Weapon::SetAutoPutaway },
	{ &EV_Weapon_UseNoAmmo,						&Weapon::SetUseNoAmmo },
	{ &EV_Weapon_SetMeansOfDeath,				&Weapon::SetMeansOfDeath },
	{ &EV_Weapon_SetWorldHitSpawn,				&Weapon::SetWorldHitSpawn },
	{ &EV_Weapon_MakeNoise,						&Weapon::MakeNoise },
	{ &EV_Weapon_SetViewModel,					&Weapon::SetViewModel },
	{ &EV_Weapon_SetRegenAmmo,					&Weapon::SetRegenAmmo },
	{ &EV_Weapon_SetRegenOnlyWhenIdle,			&Weapon::SetRegenOnlyWhenIdle },
	{ &EV_Weapon_ChangeIdle,					&Weapon::ChangeIdle },
	{ &EV_Weapon_DrawBowStrain,					&Weapon::DrawBowStrain },
	{ &EV_Weapon_AltDrawBowStrain,				&Weapon::AltDrawBowStrain },
	{ &EV_Weapon_SetAccuracy,					&Weapon::SetAccuracy },
	{ &EV_Weapon_SetReticuleTime,				&Weapon::SetReticuleTime },
	{ &EV_Weapon_SetZoomFOV,					&Weapon::SetZoomFOV },
	{ &EV_Weapon_IncrementZoomFOV,				&Weapon::IncrementZoom	},
	{ &EV_Weapon_SetZoomStage,					&Weapon::setZoomStage	},
	{ &EV_Weapon_SetStartZoom,					&Weapon::SetStartZoom },
	{ &EV_Weapon_SetEndZoom,					&Weapon::SetEndZoom },
	{ &EV_Weapon_SetZoomTime,					&Weapon::SetZoomTime },
	{ &EV_Weapon_SetAimType,					&Weapon::SetAimType },
	{ &EV_Weapon_SetFireTimer,					&Weapon::SetFireTimer },
	{ &EV_Weapon_UseSameClip,					&Weapon::UseSameClip },
	{ &EV_Weapon_SetMaxModes,					&Weapon::SetMaxModes },
	{ &EV_Weapon_SetSwitchMode,					&Weapon::SetSwitchMode },
	{ &EV_Weapon_DoneSwitchToMiddle,			&Weapon::DoneSwitchToMiddle },
	{ &EV_Weapon_DoneSwitching,					&Weapon::DoneSwitching },
	{ &EV_Weapon_TargetIdle,					&Weapon::TargetIdle },
	{ &EV_Weapon_TargetIdleThink,				&Weapon::TargetIdleThink },
	{ &EV_Weapon_SetBurstMode,					&Weapon::SetBurstMode },
	{ &EV_Weapon_FinishedFiring,				&Weapon::FinishedFiring		},
	{ &EV_Weapon_StartFiring,					&Weapon::StartFiring		},
	{ &EV_Weapon_Zoom,							&Weapon::Zoom },
	{ &EV_Weapon_EndZoom,						&Weapon::endZoom },
	{ &EV_Weapon_Rezoom,						&Weapon::rezoom },
	{ &EV_Weapon_SetTargetingSkin,				&Weapon::SetTargetingSkin		},
	{ &EV_Weapon_SetShootingSkin,				&Weapon::SetShootingSkin		},
	{ &EV_Weapon_SetFullAmmoSkin,				&Weapon::setFullAmmoSkin },
	{ &EV_Weapon_SetMoveSpeedModifier,			&Weapon::setMoveSpeedModifier },
	{ &EV_Weapon_SetShootingMoveSpeedModifier,	&Weapon::setShootingMoveSpeedModifier },
	{ &EV_Weapon_UseActorAiming,				&Weapon::UseActorAiming },
	{ &EV_Weapon_SetPowerRating,				&Weapon::SetPowerRating },
	{ &EV_Weapon_SetProjectileSpeed,			&Weapon::SetProjectileSpeed },
	{ &EV_Weapon_SetProjectileDamage,			&Weapon::SetProjectileDamage  },
	{ &EV_Weapon_ViewShake,						&Weapon::setViewShakeInfo },
	{ &EV_Weapon_AdvancedViewShake,				&Weapon::setAdvancedViewShakeInfo },
	{ &EV_Weapon_ReduceViewShake,				&Weapon::reduceViewShake },
	{ &EV_Weapon_ClearViewShake,				&Weapon::clearViewShake },
	{ &EV_ProcessGameplayData,					&Weapon::processGameplayData },

	{ &EV_Weapon_SetArcProjectile,				&Weapon::SetArcProjectile	},
	{ &EV_Weapon_SetLowArcRange,				&Weapon::SetLowArcRange		},

	{ &EV_Weapon_NoAmmoMode,					&Weapon::noAmmoMode },
	{ &EV_Weapon_NoDelay,						&Weapon::setNoDelay },
	{ &EV_Weapon_PauseRegen,					&Weapon::pauseRegen },

	{ &EV_Weapon_SetBurstModeDelay,				&Weapon::setBurstModeDelay },
	{ &EV_Weapon_SetChargedModels,				&Weapon::setChargedModels },
	{ &EV_Weapon_SetControllingProjectile,		&Weapon::setControllingProjectile },

	{ &EV_Weapon_SetCanInterruptFiringState,	&Weapon::setCanInterruptFiringState },

	{ &EV_Weapon_StartViewShake,				&Weapon::startViewShake },

	{ &EV_Weapon_SpreadAnimData,				&Weapon::setSpreadAnimData },

	{ &EV_Weapon_MaxViewShakeChange,			&Weapon::setMaxViewShakeChange },
	{ &EV_Weapon_ControlParms,					&Weapon::setControlParms },
	{ &EV_Weapon_ProjectileControlHidden,		&Weapon::setProjectileControlHidden },

	{ &EV_Weapon_MeleeParms,					&Weapon::setMeleeParms },
	{ &EV_Weapon_FireOffset,					&Weapon::setFireOffset },

	{ &EV_Weapon_AutoReload,					&Weapon::setAutoReload },
	{ &EV_Weapon_AllowAutoSwitch,				&Weapon::setAllowAutoSwitch },
	{ &EV_Weapon_ForceReload,					&Weapon::forceReload },
	{ &EV_Weapon_SetPlayMissSound,				&Weapon::SetPlayMissSound },

	{ &EV_Weapon_NextSwitchTime,				&Weapon::setNextSwitchTime },
	{ &EV_Weapon_CyclePhaserMode,				&Weapon::CyclePhaserModeEvent },
	{ &EV_Weapon_Remodulate,					&Weapon::RemodulateEvent },

	// These anim events are overridden from Entity
	{ &EV_Anim,									&Weapon::PassToAnimate },
	{ &EV_NewAnim,								&Weapon::PassToAnimate },

	{ NULL, NULL }
};

//======================
//Weapon::SetRank
//======================
void Weapon::SetRank( int order, int rank )
{
	this->order = order;
	this->rank = rank;
}

//======================
//Weapon::SetAutoPutaway
//======================
void Weapon::SetAutoPutaway( Event *ev )
{
	auto_putaway = ev->GetBoolean( 1 );
}

//======================
//Weapon::SetUseNoAmmo
//======================
void Weapon::SetUseNoAmmo( Event *ev )
{
	use_no_ammo = ev->GetBoolean( 1 );
}

//======================
//Weapon::SetStartAmmo
//======================
void Weapon::SetStartAmmo( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	startammo[firemodeindex] = ev->GetInteger( 1 );
}

void Weapon::setAmmoBoost( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );

	_ammoBoost[ firemodeindex ] = ev->GetInteger( 1 );
}

//======================
//Weapon::SetMaxChargeTime
//======================
void Weapon::SetMaxChargeTime( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	max_charge_time[firemodeindex] = ev->GetFloat( 1 );
}

//======================
//Weapon::SetAmmoRequired
//======================
void Weapon::SetAmmoRequired( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	ammorequired[firemodeindex] = ev->GetInteger( 1 );
}

//======================
//Weapon::SetAmmoType
//======================
void Weapon::SetAmmoType( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	
	if ( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) )
		ammo_type[firemodeindex] = ev->GetString( 1 );
	else
	{
		warning( "Weapon::SetAmmoType", "Invalid mode %d\n", firemodeindex );
		return;
	}
}

//======================
//Weapon::SetAmmoAmount
//======================
void Weapon::SetAmmoAmount( int amount, firemode_t mode )
{
	firemode_t clipToUse;
	
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;
	
	// If the clip can hold ammo, then set the amount in the clip to the specified amount
	if ( ( clipToUse >= 0 ) && ( clipToUse < MAX_FIREMODES ) )
	{
		if ( ammo_clip_size[clipToUse] )
			ammo_in_clip[clipToUse] = amount;
	}
	else
	{
		warning( "Weapon::SetAmmoAmount", "Invalid mode %d\n", clipToUse );
		return;
	}
}

//======================
//Weapon::SetAmmoClipSize
//======================
void Weapon::SetAmmoClipSize( Event * ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	ammo_clip_size[firemodeindex] = ev->GetInteger( 1 );
}

//======================
//Weapon::SetAmmoInClip
//======================
void Weapon::SetAmmoInClip( Event * ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	ammo_in_clip[firemodeindex] = ev->GetInteger( 1 );
}

//======================
//Weapon::SetAimAnim
//======================
void Weapon::SetAimAnim( Event *ev )
{
	str anim;
	
	anim     = ev->GetString( 1 );
	aimanim  = gi.Anim_NumForName( edict->s.modelindex, anim.c_str() );
	aimframe = ev->GetInteger( 2 );
}

void Weapon::giveAmmoBoost( Event *ev )
{
	str   ammotype;
	int   mode;
	Entity *entityToGiveAmmo;
	Sentient *sentient;
	
	
	// Get the sentient to give the ammo boost to

	entityToGiveAmmo = ev->GetEntity( 1 );
	
	if ( !entityToGiveAmmo || !entityToGiveAmmo->isSubclassOf( Sentient ) )
	{
		assert( entityToGiveAmmo );
		
		warning( "Weapon::GiveAmmoBoost", "Could not give ammo\n" );
		return;
	}
	
	sentient = reinterpret_cast<Sentient *>(entityToGiveAmmo);
	
	// Give the sentient the ammo boost
	
	for ( mode = FIRE_MODE1 ; mode < MAX_FIREMODES ; mode++ )
	{
		ammotype = GetAmmoType( ( firemode_t )mode );
		
		if ( ammotype.length() )
		{
			sentient->GiveAmmo( ammotype, this->getAmmoBoost( ( firemode_t )mode ), true );
		}
	}
}

//===============================================================
// Name:		animName
// Class:		Weapon
//
// Description: Sets the weapons animation.
// 
// Parameters:	const str& -- 
//
// Returns:		None
// 
//===============================================================
void Weapon::SetAnim( const str	&animName, Event *endevent, bodypart_t bodypart )
{
	assert( animate );
	animate->RandomAnimate( animName.c_str(), endevent, bodypart );
	AddEffectsAnims();
}

//===============================================================
// Name:		animName
// Class:		Weapon
//
// Description: Sets the weapons animation.
// 
// Parameters:	const str& -- 
//
// Returns:		None
// 
//===============================================================
void Weapon::SetAnim( const str	&animName, const Event &endevent, bodypart_t bodypart )
{
	assert( animate );
	animate->RandomAnimate( animName.c_str(), endevent, bodypart );
	AddEffectsAnims();
}

//======================
//Weapon::SetMaxRangeEvent
//======================
void Weapon::SetMaxRangeEvent( Event *ev )
{
	maxrange = ev->GetFloat( 1 );
}

//======================
//Weapon::SetMinRangeEvent
//======================
void Weapon::SetMinRangeEvent( Event *ev )
{
	minrange = ev->GetFloat( 1 );
}

//======================
//Weapon::NotDroppableEvent
//======================
void Weapon::NotDroppableEvent( Event * )
{
	notdroppable = true;
}

//======================
//Weapon::ProcessWeaponCommandsEvent
//======================
void Weapon::ProcessWeaponCommandsEvent( Event *ev )
{
	int index;
	
	index = ev->GetInteger( 1 );
	ProcessInitCommands( index );
}

//======================
//Weapon::SetFireType
//======================
void Weapon::SetFireType( Event *ev )
{
	str ftype;
	
	ftype = ev->GetString( 1 );
	
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	
	if ( !ftype.icmp( "projectile" ) )
		firetype[firemodeindex] = FT_PROJECTILE;
	else if ( !ftype.icmp( "bullet" ) )
		firetype[firemodeindex] = FT_BULLET;
	else if ( !ftype.icmp( "melee" ) )
		firetype[firemodeindex] = FT_MELEE;
	else if ( !ftype.icmp( "special_projectile" ) )
		firetype[firemodeindex] = FT_SPECIAL_PROJECTILE;
	else if ( !ftype.icmp( "none" ) )
		firetype[firemodeindex] = FT_NONE;
	else if ( !ftype.icmp( "explosion" ) )
		firetype[firemodeindex] = FT_EXPLOSION;
	else if ( !ftype.icmp( "triggerProjectile" ) )
		firetype[firemodeindex] = FT_TRIGGER_PROJECTILE;
	else if ( !ftype.icmp( "controlProjectile" ) )
		firetype[firemodeindex] = FT_CONTROL_PROJECTILE;
	else if ( !ftype.icmp( "controlZoom" ) )
		firetype[firemodeindex] = FT_CONTROL_ZOOM;
	else
		warning( "Weapon::SetFireType", "unknown firetype: %s\n", ftype.c_str() );
}

//======================
//Weapon::SetProjectile
//======================
void Weapon::SetProjectile( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	projectileModel[firemodeindex] = ev->GetString( 1 );
	CacheResource( projectileModel[firemodeindex].c_str(), this );
}

//======================
//Weapon::SetBulletDamage
//======================
void Weapon::SetBulletDamage( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	bulletdamage[firemodeindex] = ev->GetFloat( 1 );
}

//======================
//Weapon::SetBulletKnockback
//======================
void Weapon::SetBulletKnockback( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	bulletknockback[firemodeindex] = ev->GetFloat( 1 );
}

//======================
//Weapon::SetBulletRange
//======================
void Weapon::SetBulletRange( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	bulletrange[firemodeindex] = ev->GetFloat( 1 );
}

//======================
//Weapon::SetRange
//======================
void Weapon::SetRange( Event *ev )
{
	SetBulletRange( ev );
}

//======================
//Weapon::SetBulletCount
//======================
void Weapon::SetBulletCount( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	bulletcount[firemodeindex] = ev->GetFloat( 1 );
}

void Weapon::SetBulletSpread( float spreadX , float spreadY )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	bulletspread[firemodeindex].x = spreadX;
	bulletspread[firemodeindex].y = spreadY;
}

//======================
//Weapon::SetBulletSpread
//======================
void Weapon::SetBulletSpread( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	bulletspread[firemodeindex].x = ev->GetFloat( 1 );
	if (ev->NumArgs() < 2) // this shouldn't happen, but there are assets that do it
		bulletspread[firemodeindex].y = bulletspread[firemodeindex].x;
	else
		bulletspread[firemodeindex].y = ev->GetFloat( 2 );
	if (ev->NumArgs() == 5) // expanding/shrinking spread
	   {
		endbulletspread[firemodeindex].x = ev->GetFloat(3);
		endbulletspread[firemodeindex].y = ev->GetFloat(4);
		endbulletspread[firemodeindex].z = ev->GetFloat(5); // time interval
	}
	else
	   {
		endbulletspread[firemodeindex].z = 0; // make sure spread is constant if it's not variable (duh)
	   }
}

//======================
//Weapon::SetHand
//======================
void Weapon::SetHand( Event *ev )
{
	str side;
	
	side = ev->GetString( 1 );
	
	if ( !stricmp( side.c_str(), "righthand" ) || !stricmp( side.c_str(), "right" ) )
		hand = WEAPON_RIGHT;
	else if ( !stricmp( side.c_str(), "lefthand" ) || !stricmp( side.c_str(), "left" ) )
		hand = WEAPON_LEFT;
	else if ( !stricmp( side.c_str(), "dualhand" ) || !stricmp( side.c_str(), "dual" ) )
		hand = WEAPON_DUAL;
	else if ( !stricmp( side.c_str(), "any" ) )
		hand = WEAPON_ANY;
	else
	{
		warning( "Weapon::SetHand", "Unknown side %s\n", side.c_str() );
		assert( 0 );
	}
}

//======================
//Weapon::ModeSet
//======================
void Weapon::ModeSet( Event *ev )
{
	int i;
	str modestr;
	
	Event *modeev = new Event( ev->GetToken( 2 ) );
	
	modestr = ev->GetToken( 1 );
	
	firemodeindex = WeaponModeNameToNum(modestr);
	
	for( i=3; i<=ev->NumArgs(); i++ )
	{
		modeev->AddToken( ev->GetToken( i ) );
	}
	
	ProcessEvent( modeev );
	firemodeindex = FIRE_MODE1;
}

//====================
//Weapon::AutoAim
//====================
void Weapon::AutoAim( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		autoAimTargetSelectionAngle = ev->GetInteger( 1 );
		autoAimLockonAngle = ev->GetInteger( 2 );
	}
	else
	{
		autoAimTargetSelectionAngle = 60;
		autoAimLockonAngle = 15;
	}
}

//====================
//Weapon::Crosshair
//====================
void Weapon::Crosshair( Event *ev )
{
	crosshair = ev->GetBoolean( 1 );
}

//====================
//Weapon::TorsoAim
//====================
void Weapon::TorsoAim( Event *ev )
{
	torsoaim = ev->GetBoolean( 1 );
}

//====================
//Weapon::LeftAttachToTag
//====================
void Weapon::LeftAttachToTag( Event *ev )
{
	left_attachToTag = ev->GetString( 1 );
}

//====================
//Weapon::RightAttachToTag
//====================
void Weapon::RightAttachToTag( Event *ev )
{
	right_attachToTag = ev->GetString( 1 );
}

//====================
//Weapon::DualAttachToTag
//====================
void Weapon::DualAttachToTag( Event *ev )
{
	dual_attachToTag = ev->GetString( 1 );
}

//====================
//Weapon::LeftHolsterAttachToTag
//====================
void Weapon::LeftHolsterAttachToTag( Event *ev )
{
	leftholster_attachToTag = ev->GetString( 1 );
}

//====================
//Weapon::RightHolsterAttachToTag
//====================
void Weapon::RightHolsterAttachToTag( Event *ev )
{
	rightholster_attachToTag = ev->GetString( 1 );
}

//====================
//Weapon::DualHolsterAttachToTag
//====================
void Weapon::DualHolsterAttachToTag( Event *ev )
{
	dualholster_attachToTag = ev->GetString( 1 );
}

//====================
//Weapon::SetLeftHolsterAngles
//====================
void Weapon::SetLeftHolsterAngles( Event *ev )
{
	leftHolsterAngles = ev->GetVector( 1 );
}

//====================
//Weapon::SetRightHolsterAngles
//====================
void Weapon::SetRightHolsterAngles( Event *ev )
{
	rightHolsterAngles = ev->GetVector( 1 );
}

//====================
//Weapon::SetDualHolsterAngles
//====================
void Weapon::SetDualHolsterAngles( Event *ev )
{
	dualHolsterAngles = ev->GetVector( 1 );
}

//====================
//Weapon::SetHolsterScale
//====================
void Weapon::SetHolsterScale( Event *ev )
{
	holsterScale = ev->GetFloat( 1 );
}

void Weapon::setWeildedScale( Event *ev )
{
	_weildedScale = ev->GetFloat( 1 );
}

//====================
//Weapon::SetQuiet
//====================
void Weapon::SetQuiet( Event * )
{
	quiet = true;
}

//====================
//Weapon::SetLoopFire
//====================
void Weapon::SetLoopFire( Event * )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	loopfire[firemodeindex] = true;
}
/*
void Weapon::SetFullAnimFire( Event *ev )
	{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
   fullanimfire[firemodeindex] = true;
	}
*/

//======================
//Weapon::SetMeansOfDeath
//======================
void Weapon::SetMeansOfDeath( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	meansofdeath[firemodeindex] = (meansOfDeath_t )MOD_NameToNum( ev->GetString( 1 ) );
}

//======================
//Weapon::SetAimTarget
//======================
void Weapon::SetAimTarget( Entity *ent )
{
	aim_target = ent;
}

//======================
//Weapon::WorldHitSpawn
//======================
void Weapon::WorldHitSpawn( firemode_t mode, const Vector &origin, const Vector &angles, float life )
{
	if ( !worldhitspawn[mode].length() )
		return;
	
	Entity::SpawnEffect(worldhitspawn[mode], origin, angles, life);
}

//======================
//Weapon::SetWorldHitSpawn
//======================
void Weapon::SetWorldHitSpawn( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	worldhitspawn[firemodeindex] = ev->GetString( 1 );
}

void Weapon::MakeNoise( Event *ev )
{
	float radius = 500.0f;
	qboolean force = false;
	
	if ( ev->NumArgs() > 0 )
		radius = ev->GetFloat( 1 );
	
	if ( ev->NumArgs() > 1 )
		force = ev->GetBoolean( 2 );
	
	if ( attached && ( next_noise_time <= level.time || force ) )
	{
		BroadcastSound( radius , SOUNDTYPE_WEAPONFIRE );
		next_noise_time = level.time + 1.0f;
	}
}

void Weapon::SetViewModel( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		viewmodel = ev->GetString( 1 );
		
		gi.setviewmodel( edict, viewmodel );
		//setViewModel( viewmodel );
	}
}

void Weapon::SetRegenAmmo( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		_regenAmount[ firemodeindex ] = ev->GetInteger( 1 );	

		_regenTime[ firemodeindex ] = 1.0; // default time
	}

	if ( ev->NumArgs() > 1 )
	{
		_regenTime[ firemodeindex ] = ev->GetFloat( 2 );
	}

	turnThinkOn();
}

//----------------------------------------------------------------
// Name:			SetRegenOnlyWhenIdle
// Class:			Weapon
//
// Description:		Specifies that this weapon only regenerates ammo when it is idle (not shooting)
//
// Parameters:		Event *ev
//
// Returns:			none
//----------------------------------------------------------------

void Weapon::SetRegenOnlyWhenIdle( Event * )
{
	_regenOnlyWhenIdle[ firemodeindex ] = true;
}

void Weapon::ChangeIdle( Event * )
{
	ForceIdle();
	
	if ( !owner )
	{
		return;
	}
}

void Weapon::DrawBowStrain( Event * )
{
	if ( animate->HasAnim( "draw_strain" ) )
		animate->RandomAnimate( "draw_strain" );
}

void Weapon::AltDrawBowStrain( Event * )
{
	if ( animate->HasAnim( "alternate_draw_strain" ) )
		animate->RandomAnimate( "alternate_draw_strain" );
}

void Weapon::SetAccuracy( Event *ev )
{
	if ( ev->NumArgs() < 6 )
	{
		gi.DPrintf("SetAccuracy: Too few parameters\n");
		return;
	}
	firemode_t mode = WeaponModeNameToNum( ev->GetToken( 1 ) );
	accuracy[mode][ACCURACY_STOPPED] = ev->GetFloat( 2 );
	accuracy[mode][ACCURACY_CHANGE] = ev->GetFloat( 3 );
	accuracy[mode][ACCURACY_WALK] = ev->GetFloat( 4 );
	accuracy[mode][ACCURACY_RUN] = ev->GetFloat( 5 );
	accuracy[mode][ACCURACY_CROUCH] = ev->GetFloat( 6 );
}

void Weapon::SetZoomFOV( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		zoomfov = ev->GetFloat( 1 );
	}
}

void Weapon::SetReticuleTime( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		reticuletime = ev->GetFloat( 1 );
}

void Weapon::SetStartZoom( Event* ev )
{
	if(ev == 0)
		return;
	
	startzoom = ev->GetFloat(1);
}

void Weapon::SetEndZoom( Event* ev )
{
	if(ev == 0)
		return;
	
	endzoom = ev->GetFloat(1);
}

void Weapon::SetZoomTime( Event* ev )
{
	if(ev == 0)
		return;
	
	zoomtime = ev->GetFloat(1);
}

void Weapon::SetAimType( Event *ev )
{
	
	str aimstr;
	
	Sentient *owner;
	Player *player = NULL;
	owner = this->owner;
	assert( owner );
	if ( owner->isSubclassOf( Player ) )
		player = ( Player * )owner;
	
	if ( ev->NumArgs() > 0 )
		aimstr = ev->GetString( 1 );
	
	// Crouching is a special case... you'll always have the "crouch" accuracy
	// rating in your crouched, regardless of whether you're walking or not.
	if ( ( player && player->GetCrouch() ) || ( aimstr == "crouch" ) )
		aimtype = ACCURACY_CROUCH;
	else 
	{
		if ( aimstr == "stopped" )
			aimtype = ACCURACY_STOPPED;	
		if ( aimstr == "walk" )
			aimtype = ACCURACY_WALK;
		if ( aimstr == "run" )
			aimtype = ACCURACY_RUN;
		if ( aimstr == "change" )
			aimtype = ACCURACY_CHANGE;
	}
	
	if ( ( aimstr != "stopped" ) && ( aimstr != "walk" ) && ( aimstr != "run" ) && ( aimstr != "crouch" ) && ( aimstr != "change" ) )
	{
		warning("SetAimType: Invalid aimtype, %s, defaulting to stopped",aimstr);
		aimtype = ACCURACY_STOPPED;
	}
	
	if ( g_showaccuracymod->integer )
		gi.DPrintf("Accuracy Mod: %s = %f\n", aimstr.c_str(), accuracy[curmode][aimtype] );
}

void Weapon::SetFireTimer( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	
	fire_timer[firemodeindex] = ev->GetFloat( 1 );
}

void Weapon::UseSameClip( Event * )
{
	usesameclip = true;
}

void Weapon::SetMaxModes( Event *ev )
{
	if ( ev->NumArgs() < 1 )
	{
		maxmode = FIRE_MODE2;
		return;
	}
	
	maxmode = WeaponModeNameToNum( ev->GetToken( 1 ) );
}

void Weapon::SetSwitchMode( Event * )
{
	switchmode = true;
}
// *************

void Weapon::SetBurstMode( Event *ev )
{
	burstmode[firemodeindex] = true;
	if ( ev->NumArgs() > 0 )
		burstcountmax = ev->GetInteger( 1 );
	else
		burstcountmax = 10; // Default to 10
	
	burstcount = burstcountmax;
}

void Weapon::setBurstModeDelay( Event *ev )
{
	_burstModeDelay[ firemodeindex ] = ev->GetFloat( 1 );
}

// GetTargetedEntity
//
// Returns the entity that is targeted by the weapon.
// If there is not an entity, 0 is returned.
void Weapon::CheckForTargetedEntity( void )
{

}

//-----------------------------------------------------
//
// Name:		zoomFov
// Class:		Weapon
//
// Description:	Changes the zoom fov from Normal FOV to FOV 1 to FOV 2 then back to normal fov
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Weapon::setZoomStage( Event* ev )
{
	changeZoomStage( ev->GetFloat( 1 ), ev->GetFloat( 2 ) );
}

void Weapon::SetTargetingSkin( Event *ev )
{
	targetingSkin = ev->GetInteger( 1 );
}

void Weapon::SetShootingSkin( Event *ev )
{
	shootingSkin = ev->GetInteger( 1 );
}

void Weapon::setFullAmmoSkin( Event *ev )
{
	_fullAmmoSkin = ev->GetInteger( 1 );

	_fullAmmoMode = WeaponModeNameToNum( ev->GetString( 2 ) );

	turnThinkOn();
}

//----------------------------------------------------------------
// Name:			setMoveSpeedModifier
// Class:			Weapon
//
// Description:		Sets the move speed modifier (when not firing)
//
// Parameters:		Event *ev			- float, specifies modifier
//
// Returns:			none
//----------------------------------------------------------------
void Weapon::Uninitialize(void)
{
	if( _zoomStage == ZOOM_STAGE_1 || _zoomStage == ZOOM_STAGE_2 )
	{
		endZoom();
	}
}

//----------------------------------------------------------------
// Name:			UseActorAiming
// Class:			Weapon
//
// Description:		Tells the weapon to use the tag_barrel for aiming, no matter who is holding it.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Weapon::UseActorAiming( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		useActorAiming = ev->GetBoolean( 1 );
	else
		useActorAiming = true;
}

//----------------------------------------------------------------
// Name:			setViewShakeInfo
// Class:			Weapon
//
// Description:		Sets the magnitude and duration that the view should shake when firing the weapon
//
// Parameters:		Event *ev			- float, specifies the magnitude
//										  float, specifies the duration (optional)
//
// Returns:			none
//----------------------------------------------------------------
void Weapon::setViewShakeInfo( Event *ev )
{
	_viewShakeMagnitude[ firemodeindex ] = ev->GetFloat( 1 );

	if ( ev->NumArgs() > 1 )
	{
		_viewShakeDuration[ firemodeindex ] = ev->GetFloat( 2 );
	}
	else
	{
		_viewShakeDuration[ firemodeindex ] = FRAMETIME;
	}
}

void Weapon::setAdvancedViewShakeInfo( Event *ev )
{
	_viewMinShake[ firemodeindex ] = ev->GetVector( 1 );
	_viewMaxShake[ firemodeindex ] = ev->GetVector( 2 );

	if ( ev->NumArgs() > 2 )
	{
		_viewShakeDuration[ firemodeindex ] = ev->GetFloat( 3 );
	}
	else
	{
		_viewShakeDuration[ firemodeindex ] = FRAMETIME;
	}

	if ( ev->NumArgs() > 3 )
	{
		_viewShakeOverride[ firemodeindex ] = ev->GetBoolean( 4 );
	}
	else
	{
		_viewShakeOverride[ firemodeindex ] = false;
	}
}

//--------------------------------------------------------------
// Name:		SetPowerRating()
// Class:		Weapon
//
// Description:	Calls SetPowerRating()
//
// Parameters:	Event *ev -- Event with the rating
//
// Returns:		None
//--------------------------------------------------------------
void Weapon::SetPowerRating( Event *ev )
{
	SetPowerRating( ev->GetFloat( 1 ) );
}

//--------------------------------------------------------------
// Name:		SetProjectileDamage()
// Class:		Weapon
//
// Description:	Calls SetProjectileDamage
//
// Parameters:	Event *ev -- Event with the damage
//
// Returns:		None
//--------------------------------------------------------------
void Weapon::SetProjectileDamage( Event *ev )
{
	SetProjectileDamage(ev->GetFloat( 1 ) );
}

//--------------------------------------------------------------
// Name:		SetProjectileSpeed()
// Class:		Weapon
//
// Description:	Calls SetProjectileSpeed
//
// Parameters:	Event *ev -- Event with the speed of the projectile
//
// Returns:		None
//--------------------------------------------------------------
void Weapon::SetProjectileSpeed( Event *ev )
{
	SetProjectileSpeed(ev->GetFloat( 1 ) );
}

void Weapon::SetArcProjectile( Event *ev )
{
	_arcProjectile = ev->GetBoolean( 1 );
}

void Weapon::SetLowArcRange( Event *ev )
{
	_lowArcRange = ev->GetFloat( 1 );
}

void Weapon::SetPlayMissSound( Event *ev )
{
	_playMissSound = ev->GetBoolean( 1 );
}

void Weapon::noAmmoMode( Event * )
{
	_noAmmoMode[ firemodeindex ] = true;
}

void Weapon::setNoDelay( Event * )
{
	_noDelay[ firemodeindex ] = true;
}

void Weapon::pauseRegen( Event * )
{
	int i;

	for( i = 0 ; i < MAX_FIREMODES ; i++ )
	{
		if ( ( _regenAmount[ i ] > 0 ) )
		{
			_nextRegenTime[ i ] = level.time + _regenTime[ i ] + 0.5f;
		}
	}
}

void Weapon::setChargedModels( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	_chargedModels[ firemodeindex ] = ev->GetInteger( 1 );
}

void Weapon::setControllingProjectile( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		_controllingProjectile = ev->GetBoolean( 1 );
	}
	else
	{
		_controllingProjectile = true;
	}
}

void Weapon::setCanInterruptFiringState( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		_canInterruptFiringState = ev->GetBoolean( 1 );
	else
		_canInterruptFiringState = true;
}

void Weapon::setSpreadAnimData( Event *ev )
{
	_spreadAnims[ firemodeindex ] = ev->GetInteger( 1 );
	_spreadTime[ firemodeindex ]  = ev->GetFloat( 2 );
}

void Weapon::setMaxViewShakeChange( Event *ev )
{
	_maxViewShakeChange = ev->GetFloat( 1 );
}

void Weapon::setControlParms( Event *ev )
{
	_controlEmitterName = ev->GetString( 1 );
	_controlSoundName   = ev->GetString( 2 );
}

void Weapon::setProjectileControlHidden( Event *ev )
{
	_controllingProjectileHidden = ev->GetBoolean( 1 );

	if ( _controllingProjectileHidden && _controllingProjectile )
	{
		// Turn off emitter

		clearCustomEmitter( _controlEmitterName );
	}
	else if ( !_controllingProjectileHidden && _controllingProjectile )
	{
		// Turn on emitter

		setCustomEmitter( _controlEmitterName );
	}
}

void Weapon::setMeleeParms( Event *ev )
{
	_meleeWidth[ firemodeindex ] = ev->GetFloat( 1 );
	_meleeHeight[ firemodeindex ] = ev->GetFloat( 2 );
	_meleeLength[ firemodeindex ] = ev->GetFloat( 3 );
}

void Weapon::setFireOffset( Event *ev )
{
	_fireOffset[ firemodeindex ] = ev->GetVector( 1 );
}

void Weapon::setAutoReload( Event *ev )
{
	_autoReload = ev->GetBoolean( 1 );
}

void Weapon::setAllowAutoSwitch( Event *ev )
{
	_allowAutoSwitch = ev->GetBoolean( 1 );
}

void Weapon::forceReload( Event * )
{
	ForceReload();
}
