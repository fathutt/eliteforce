// GAME-10: Decomposed (core Actor lifecycle, CLASS_DECLARATION and global AI helpers)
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
#include "player_start.h"
#include "characterstate.h"
#include "weaputils.h"
#include "player.h"
#include "armor.h"
#include "groupcoordinator.h"
#include "gameplaymanager.h"
#include "teammateroster.h"
#include "talk.h"
#include "equipment.h"
#include "cloak_system.h"
#include "actor_acting.h"
#include "ai_unified.h"
#include "eps_grid.h"

Container<Actor *> SleepList;                   //All actors in the level that are asleep
Container<Actor *> ActiveList;                  //All actors in the level that are active
Container<Sentient *> TeamMateList;             //Global list of all teammates
Container<BehaviorPackageType_t *> PackageList; //Global list of all behavior packages ( in BehaviorPackages.txt )

extern Container<int> SpecialPathNodes;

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
		{ &EV_Damage,									&Actor::StitchGuardedArmorDamage				},
		{ &EV_Pain, 									&Actor::StitchGuardedPain						},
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
		{ &EV_HeardSound,								&Actor::StitchGuardedHeardSound					},
		{ &EV_Actor_BroadcastAlert, 					&Actor::StitchGuardedBroadcastAlert				},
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
		

		{ &EV_Sentient_GroupMemberInjured,				&Actor::StitchGuardedGroupMemberInjured			},
		{ &EV_Actor_EvaluateEnemies,					&Actor::EvaluateEnemies							},
		{ &EV_Actor_ForgetEnemies,						&Actor::ForgetEnemies							},
		{ &EV_Actor_SetPostureStateMap,					&Actor::LoadPostureStateMachine					},
		{ &EV_Posture_Anim_Done,						&Actor::PostureAnimDone							},
		{ &EV_Actor_SendEventToGroup,					&Actor::StitchGuardedSendEventToGroup			},
		{ &EV_Actor_GroupAttack,						&Actor::StitchGuardedGroupAttack				},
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
   SetActorFlag( ACTOR_FLAG_STITCH_DORMANT,				false );
   stitchSection = -1;
   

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

	if ( groupcoordinator )
		groupcoordinator->RemoveEntityFromGroup( this , GetGroupID() );

	if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
	{
		StopDialog();
	}

	hz_sim::CloakSystemManager::Get().RemoveActor( entnum );
	hz_sim::ActorActingManager::Get().RemoveActor( entnum );
	hz_sim::UnifiedAiSystem::Get().RemoveGroupMember( entnum );
		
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
void Actor::Sleep( Event * )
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
void Actor::Wakeup( Event * )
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

	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;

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

void Actor::UpdateStitchSectionFromOrigin( void )
	{
	if ( gi.GetStitchSectionForPoint )
		{
		stitchSection = gi.GetStitchSectionForPoint( origin );
		}
	}

void Actor::SyncStitchDormancy( void )
	{
	if ( stitchSection < 0 )
		{
		UpdateStitchSectionFromOrigin();
		}
	if ( stitchSection < 0 || inheritsFrom( "AmbientCrew" ) )
		{
		if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
			{
			SetActorFlag( ACTOR_FLAG_STITCH_DORMANT, false );
			flags &= ~FL_PARTIAL_IMMOBILE;
			total_delta = vec_zero;
			if ( !deadflag && actortype != IS_INANIMATE )
				Wakeup();
			}
		return;
		}
	const bool shouldHibernate = ( stitchSection != level.activeStitchSection );
	const bool wasDormant = ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) != qfalse );
	if ( shouldHibernate )
		{
		if ( !wasDormant )
			{
			SetActorFlag( ACTOR_FLAG_STITCH_DORMANT, true );
			flags |= FL_PARTIAL_IMMOBILE;
			velocity = vec_zero;
			total_delta = vec_zero;
			Sleep();
			}
		}
	else if ( wasDormant )
		{
		SetActorFlag( ACTOR_FLAG_STITCH_DORMANT, false );
		flags &= ~FL_PARTIAL_IMMOBILE;
		velocity = vec_zero;
		total_delta = vec_zero;
		if ( !deadflag && actortype != IS_INANIMATE )
			{
			Wakeup();
			}
		}
	}

void Actor::StitchGuardedArmorDamage( Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		{
		Entity *inflictor = ( ev->NumArgs() >= 2 ) ? ev->GetEntity( 2 ) : NULL;
		Entity *attacker = ( ev->NumArgs() >= 3 ) ? ev->GetEntity( 3 ) : NULL;
		const bool playerAttack = ( attacker && attacker->isSubclassOf( Player ) ) ||
								  ( inflictor && inflictor->isSubclassOf( Player ) );
		if ( !playerAttack )
			return;
		}
	ArmorDamage( ev );
	}

void Actor::StitchGuardedHeardSound( Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;
	HeardSound( ev );
	}

void Actor::StitchGuardedBroadcastAlert( Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;
	BroadcastAlert( ev );
	}

void Actor::StitchGuardedPain( Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;
	Pain( ev );
	}

void Actor::StitchGuardedGroupMemberInjured( Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;
	GroupMemberInjured( ev );
	}

void Actor::StitchGuardedGroupAttack( Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;
	GroupAttack( ev );
	}

void Actor::StitchGuardedSendEventToGroup( Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;
	SendEventToGroup( ev );
	}

//
// Name:        Start()
// Parameters:  Event *ev
// Description: Handles some initialization of the Actor
//
void Actor::Start( Event * )
	{
	// Register with other parts of self if there are any
	if ( target.length() > 0 )
		PostEvent( EV_ActorRegisterSelf, FRAMETIME );

	// Align our movement and anim dirs
	Vector animDir;
	angles.AngleVectors( &animDir );

	movementSubsystem->setMoveDir( animDir );
	movementSubsystem->setAnimDir( animDir );

	_dropActorToGround();

	UpdateStitchSectionFromOrigin();
	if ( stitchSection > 0 && stitchSection != level.activeStitchSection && !inheritsFrom( "AmbientCrew" ) )
		{
		SetActorFlag( ACTOR_FLAG_STITCH_DORMANT, true );
		flags |= FL_PARTIAL_IMMOBILE;
		velocity = vec_zero;
		total_delta = vec_zero;
		Sleep();
		}
	else
		{
		SetActorFlag( ACTOR_FLAG_STITCH_DORMANT, false );
		Wakeup();
		enemyManager->TrySleep();
		}
	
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
// Name:        SetAlertThread()
// Parameters:  Event *ev
// Description: Sets the alert_thread
//
void Actor::SetAlertThread ( Event *ev	)
	{
	alert_thread = ev->GetString( 1 );
	}

void Actor::RunAlertThread ( Event *	)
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

void Actor::SetKillThreadEvent( Event *ev )
   {
   kill_thread = ev->GetString( 1 );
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

void Actor::TurnAIOn(Event *)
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

void Actor::TurnAIOff( Event *	)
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
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;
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
	
	// process the list in reverse order in case SleepList is changed
	for( int i = SleepList.NumObjects(); i > 0; i-- )
		{
		actor = SleepList.ObjectAt( i );

		if ( actor && !actor->GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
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

void Actor::_printDebugInfo(const str &laststate , const str &currentState , const str &legAnim , const str &torsoAnim )
	{
	// Print Debug Stuff
   gi.Printf( "\n");
	gi.Printf( "Name         : %s\n", name.c_str()            );
	gi.Printf( "TargetName   : %s\n", targetname.c_str()      );
	gi.Printf( "EntNum       : %d\n", entnum                  );
	gi.Printf( "\n" );
	
	switch( showStates )
		{
		case DEBUG_STATES_ONLY:
         gi.Printf( "StateMap or Package: %s\n", statemap_name.c_str()       );
         gi.Printf( "LastState     : %s\n", laststate.c_str()                );
			gi.Printf( "CurrentState  : %s\n", currentState.c_str()             );
			break;

		case DEBUG_STATES_BEHAVIORS:
         gi.Printf( "StateMap or Package: %s\n", statemap_name.c_str()       );
         gi.Printf( "LastState     : %s\n", laststate.c_str()                );
			gi.Printf( "CurrentState  : %s\n", currentState.c_str()             );
			gi.Printf( "\n" );
			if ( behavior )
				{
				gi.Printf( "Behavior      : %s\n", behavior->getClassname()      );
				if ( behavior->GetInternalStateName().length() )
					gi.Printf( "Internal Behavior State: %s\n" , behavior->GetInternalStateName().c_str() );
				else
					gi.Printf( "Internal Behavior State: Unspecified\n" );
				}

			if ( headBehavior )
				gi.Printf( "HeadBehavior  : %s\n", headBehavior->getClassname()  );
			
			if ( eyeBehavior )
				gi.Printf( "EyeBehavior   : %s\n", eyeBehavior->getClassname()   );

			if ( torsoBehavior )
				gi.Printf( "TorsoBehavior : %s\n", torsoBehavior->getClassname() );
			break;

		case	DEBUG_ALL:
         gi.Printf( "StateMap or Package: %s\n", statemap_name.c_str()       );
         gi.Printf( "LastState     : %s\n", laststate.c_str()                );
			gi.Printf( "CurrentState  : %s\n", currentState.c_str()             );
			gi.Printf( "\n" );
			if ( behavior )
				{
				gi.Printf( "Behavior      : %s\n", behavior->getClassname()      );
				if ( behavior->GetInternalStateName().length() )
					gi.Printf( "Internal Behavior State: %s\n" , behavior->GetInternalStateName().c_str() );
				else
					gi.Printf( "Internal Behavior State: Unspecified\n" );
				}

			if ( headBehavior )
				gi.Printf( "HeadBehavior  : %s\n", headBehavior->getClassname()  );
			
			if ( eyeBehavior )
				gi.Printf( "EyeBehavior   : %s\n", eyeBehavior->getClassname()   );

			if ( torsoBehavior )
				gi.Printf( "TorsoBehavior : %s\n", torsoBehavior->getClassname() );
			gi.Printf( "\n" );
			gi.Printf( "LegAnim       : %s\n", legAnim.c_str()                  );
			gi.Printf( "TorsoAnim     : %s\n", torsoAnim.c_str()                );
			
			break;

		default:
			return;
		}
	}

void AI_DisplayInfo( void )
   {
   if ( ai_numactive->integer )
		{
		gi.Printf( "Active actors - %d\n", ActiveList.NumObjects() );
		}
   }

//----------------------------------------------------------------
// Name:			FindActorByName
// Class:			Actor
//
// Description:		Goes through the ActiveList and finds an actor with
//					the matching name.
//
// Parameters:		const str &name -- The name
//
// Returns:			Actor pointer, or NULL if it's not found
//----------------------------------------------------------------
Actor* Actor::FindActorByName(const str &charName)
{
	int i;
	Actor *act;
	for ( i=1; i<=ActiveList.NumObjects(); i++ )
		{
		act = ActiveList.ObjectAt(i);
		if ( !act )
			continue;

		if ( act->targetname == charName )
			return act;
		}

	return NULL;
}

void Actor::PrintDebugMessage( Event *ev )
{
	str msg = ev->GetString( 1 );
	gi.WDPrintf( "\n--------------------------------------------------------------\n" );
	gi.WDPrintf( msg + "\n" );
	gi.WDPrintf( "--------------------------------------------------------------\n" );
		
}

void Actor::processGameplayData( Event * )
{

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( !gpm->hasObject(getArchetype()) )
		return;

	str objname = getArchetype();
	
	// Grab our FOV From the GPD	
	if ( gpm->hasProperty(objname, "fov") )
		sensoryPerception->SetFOV( gpm->getFloatValue( objname , "fov" ));

	// Grab our PlayerHateModifier
	
	// Grab our VisionDistance
	if ( gpm->hasProperty(objname, "visiondistance" ) )
		sensoryPerception->SetVisionDistance( gpm->getFloatValue( objname , "visiondistance" ) );
}

void Actor::SetSelfDetonateModel ( Event * ev )
{
	explosionModel = ev->GetString ( 1 );
}

void Actor::PrepareToFailMission( Event *ev )
{
	float time; 
	str reason;

	time = ev->GetFloat( 1 );
	reason = "DefaultFailure";
	if ( ev->NumArgs() > 1 )
		reason = ev->GetString( 2 );

	Event *failureEvent;
	failureEvent = new Event(EV_Actor_FailMission);
	failureEvent->AddString( reason );

	PostEvent( failureEvent, time );
}

void Actor::FailMission( Event *ev )
{
	str reason = "DefaultFailure";
	if ( ev->NumArgs() > 0 )
		reason = ev->GetString( 1 );

	G_MissionFailed(reason);
}

void Actor::DebugEvent( Event * )
{
	//Here to catch when a state hits a debug event
}

//-----------------------------------------------------------------
// Note:  This Needs to be its own class
//-----------------------------------------------------------------
void Actor::AddCustomThread( Event *ev )
{
	AddCustomThread( ev->GetString( 1 ) , ev->GetString( 2 ) );
}

void Actor::AddCustomThread( const str& threadType , const str& threadName )
{
	//First Search the container to see if we already have a custom thread with 
	//the specified type.  If we don't great, we'll just add this thing. If we do
	//then we are going to replace the threadName with the one passed in
	for ( const auto &threadListEntry : threadList )
		{
		if ( !stricmp(threadListEntry->threadType.c_str() , threadType.c_str() ) )
			{
			threadListEntry->threadName = threadName;
			return;
			}
		}

	//Since we didn't find a matching threadType, we'll just add what we need.
	auto threadListEntry = std::make_unique<threadlist_t>();

	threadListEntry->threadType = threadType;
	threadListEntry->threadName = threadName;

	threadList.push_back( std::move( threadListEntry ) );

}

bool Actor::HaveCustomThread( const str& threadType )
{
	// Search the container to see if we have a threadType entry matching the
	// threadType we're looking for.
	for ( const auto &threadListEntry : threadList )
		{
		if ( !stricmp(threadListEntry->threadType.c_str() , threadType.c_str() ) )
			{
			return true;
			}
		}

	return false;
}

void Actor::RunCustomThread( const str& threadType )
{
	str	threadName;

	// Search the container to see if we have a threadType entry matching the
	// threadType we're looking for.
	for ( const auto &threadListEntry : threadList )
		{
		if ( !stricmp(threadListEntry->threadType.c_str() , threadType.c_str() ) )
			{
			threadName = threadListEntry->threadName;
			if ( threadName.length() )
				{
				ExecuteThread(threadName,true,this);
				}
			}
		}
}

const str Actor::GetCustomThread( const str& threadType )
{
	str threadName;

	// Search the container to see if we have a threadType entry matching the
	// threadType we're looking for.
	for ( const auto &threadListEntry : threadList )
		{
		if ( !stricmp(threadListEntry->threadType.c_str() , threadType.c_str() ) )
			{
			return threadListEntry->threadName;
			}
		}

	return threadName;
}

void Actor::LevelAIOff()
{
	//Okay, since we don't want to turn on every single AI in the game
	//when we get a level.ai_on event -- Only the AI that were on before
	//we need to only turn off the AI that is on
	if ( GetActorFlag( ACTOR_FLAG_AI_ON ) )
		{
		_levelAIOff = true;
		TurnAIOff();
		}
}

void Actor::LevelAIOn()
{
	if ( GetActorFlag( ACTOR_FLAG_AI_ON ) ) return;

	if ( _levelAIOff )
		{
		_levelAIOff = false;
		TurnAIOn();
		}
}

Actor *Actor::FindPartActor( const char *name )
	{
	int current_part;
	part_t *part;
	Entity *partent;
	Actor *partact;

	for ( current_part = 1 ; current_part <= parts.NumObjects() ; current_part++ )
		{
		part = &parts.ObjectAt( current_part );

		partent = part->ent;
		partact = (Actor *)partent;

		if ( partact && ( partact->part_name == name ) )
			return partact;
		}

	return NULL;
	}

void Actor::SendCommand( Event *ev )
	{
	str command;
	str part_to_send_to;
	int i;
	part_t *part;
	Actor *partact;

	command = ev->GetString( 1 );
	part_to_send_to = ev->GetString( 2 );

	if ( ( command.length() == 0 ) || ( part_to_send_to.length() == 0 ) )
		return;

	for( i = 1 ; i <= parts.NumObjects(); i++ )
		{
		part = &parts.ObjectAt( i );

		partact = ( Actor * )(Entity *)part->ent;

		if ( partact && ( partact->part_name == part_to_send_to ) )
			{
			partact->command = command;
			}
		}
	}

void Actor::SetSimplifiedThink( Event *ev )
	{
	if ( ( ev->NumArgs() > 0 ) && ( ev->GetBoolean( 1 ) == false ) )
		thinkStrategy = std::make_unique<DefaultThink>();
	else
		thinkStrategy = std::make_unique<SimplifiedThink>( (Actor *)this );
	}

void Actor::UpdateBossHealth( Event *ev )
	{
	bool update = true;
	bool forceBar = false;

	if ( ev->NumArgs() > 0 )
		update = ev->GetBoolean( 1 );

	if ( ev->NumArgs() > 1 )
		forceBar = ev->GetBoolean( 2 );

	if ( !update && GetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH ) )
		{
		char bosshealth_string[20];
		snprintf( bosshealth_string, sizeof( bosshealth_string ), "%.5f", 0.0 );
		gi.cvar_set( "bosshealth", bosshealth_string );
		}	

	SetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH, update );
	SetActorFlag( ACTOR_FLAG_FORCE_LIFEBAR , forceBar );

	}

void Actor::SetMaxBossHealth( Event *ev )
	{
	max_boss_health = ev->GetFloat( 1 );
	}

qboolean Actor::CanJump( void )
	{
	return ( animate->HasAnim( "jump" ) && animate->HasAnim( "fall" ) && animate->HasAnim( "land" ) );
	}

qboolean Actor::GetNotifyFlag( int flag )
	{
	unsigned int *flags;
	int index;

	if ( flag > NOTIFY_FLAG_MAX )
		{
		gi.WDPrintf( "Actor flag %d out of range\n", flag );
		return false;
		}

	index = flag / 32;

	switch( index )
		{
		case 0 :
			flags = &notify_flags1;
			break;

		default :
			gi.WDPrintf( "Notify flag %d out of range\n", flag );
			return false;
		}

	if ( *flags & ( 1 << flag ) )
		return true;
	else
		return false;
	}

void Actor::Name(	Event *ev )
	{
	name = ev->GetString( 1 );
	}

void Actor::SetupTriggerField( Event *ev )
	{
	Vector min;
	Vector max;
	TouchField *trig;

	min = ev->GetVector( 1 );
	max = ev->GetVector( 2 );

	min = min + origin;
	max = max + origin;

	trig = new TouchField;
	trig->Setup( this, EV_ActorTriggerTouched, min, max, TRIGGER_PLAYERS | TRIGGER_MONSTERS );
	trigger = trig;
	}

void Actor::TriggerTouched( Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;

	Entity *other;

	other = ev->GetEntity( 1 );

	if (
         ( other->movetype != MOVETYPE_NONE ) &&
         ( other->movetype != MOVETYPE_STATIONARY ) &&
         ( IsEntityAlive( other ) )
      )
		AddStateFlag( STATE_FLAG_TOUCHED );
	}

void Actor::SetOnUseThread( Event *ev )
	{
	onuse_thread_name = ev->GetString( 1 );
	}

void Actor::ClearOnUseThread( Event * )
	{
	onuse_thread_name = "";
	}

void Actor::Think( void	)
	{
	if ( !Director.PlayerReady() )
		{
		last_time_active = level.time;
		return;
		}
	if ( stitchSection < 0 || ( origin - last_origin ).lengthSquared() > 2000.0f * 2000.0f )
		{
		UpdateStitchSectionFromOrigin();
		SyncStitchDormancy();
		}
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		{
		last_time_active = level.time;
		return;
		}
		
	if ( thinkStrategy )
		thinkStrategy->Think( *this );	

	if ( !level.ai_on )
		LevelAIOff();
	else
		LevelAIOn();

	UpdateHazardCloakAndZeroG( level.frametime );
	if ( GetActorFlag( ACTOR_FLAG_TURRET_MODE ) && !hz_sim::EpsGridManager::Get().AreTurretsPowered() )
		{
		enemyManager->ClearCurrentEnemy();
		combatSubsystem->StopFireWeapon();
		}

	/*
	Vector BS( 0 , 0 , 100 );
	
	
	G_DrawDebugNumber( origin + BS , currentHelperNode.nodeID , 1 , 0 , 1, 0 );
	if ( currentHelperNode.node )
		{
		if ( currentHelperNode.node->isReserved() )
			G_DebugLine( centroid, currentHelperNode.node->origin, 1.0f, 1.0f, 1.0f, 1.0f );
		}
	*/
	

/*
	str pState;
	switch ( movementSubsystem->getPostureState() )
		{
		case POSTURE_TRANSITION_STAND_TO_CROUCH:	
			pState = "POSTURE_TRANSITION_STAND_TO_CROUCH\n";
		break;

		case POSTURE_TRANSITION_STAND_TO_PRONE:
			pState = "POSTURE_TRANSITION_STAND_TO_PRONE\n";
		break;

		case POSTURE_TRANSITION_STAND_TO_LEAN_LEFT_DUAL:
			pState = "POSTURE_TRANSITION_STAND_TO_LEAN_LEFT_DUAL\n";
		break;

		case POSTURE_TRANSITION_STAND_TO_LEAN_RIGHT_DUAL:
			pState = "POSTURE_TRANSITION_STAND_TO_LEAN_RIGHT_DUAL\n";
		break;

		case POSTURE_TRANSITION_CROUCH_TO_STAND:
			pState = "POSTURE_TRANSITION_CROUCH_TO_STAND\n";
		break;

		case POSTURE_TRANSITION_CROUCH_TO_PRONE:
			pState = "POSTURE_TRANSITION_CROUCH_TO_PRONE\n";
		break;

		case POSTURE_TRANSITION_PRONE_TO_CROUCH:
			pState = "POSTURE_TRANSITION_PRONE_TO_CROUCH\n";
		break;

		case POSTURE_TRANSITION_PRONE_TO_STAND:
			pState = "POSTURE_TRANSITION_PRONE_TO_STAND\n";
		break;

		case POSTURE_TRANSITION_LEAN_LEFT_DUAL_TO_STAND:
			pState = "POSTURE_TRANSITION_LEAN_LEFT_DUAL_TO_STAND\n";
		break;

		case POSTURE_TRANSITION_LEAN_RIGHT_DUAL_TO_STAND:
			pState = "POSTURE_TRANSITION_LEAN_RIGHT_DUAL_TO_STAND\n";
		break;

		case POSTURE_STAND:
			pState = "POSTURE_STAND\n";
		break;

		case POSTURE_CROUCH:
			pState = "POSTURE_CROUCH\n";
		break;

		case POSTURE_PRONE:
			pState = "POSTURE_PRONE\n";
		break;

		case POSTURE_LEAN_LEFT_DUAL:
			pState = "POSTURE_LEAN_LEFT_DUAL\n";
		break;

		case POSTURE_LEAN_RIGHT_DUAL:
			pState = "POSTURE_LEAN_RIGHT_DUAL\n";
		break;
		}

	gi.Printf( pState.c_str() );	
	*/
	}

void Actor::Active( Event *ev )
	{
	int active_flag;

	if ( ev->NumArgs() > 0 )
		{
		active_flag = ev->GetInteger( 1 );

		if ( active_flag )
			SetActorFlag( ACTOR_FLAG_INACTIVE, false );
		else
			SetActorFlag( ACTOR_FLAG_INACTIVE, true );
		}
	}

void Actor::ChangeType( Event *ev )
	{
	velocity = vec_zero;
	setModel( ev->GetString( 1 ) );
	PostEvent( EV_Actor_Wakeup, FRAMETIME );
	NoLerpThisFrame();
	}

void Actor::GetStateAnims( Container<const char *> *c )
   {
	if ( statemap )
		statemap->GetAllAnims( c );
   }

void Actor::Touched(	Event *ev )
	{
	if ( GetActorFlag( ACTOR_FLAG_STITCH_DORMANT ) )
		return;

	Entity *other;

	other = ev->GetEntity( 1 );

	sensoryPerception->Stimuli( STIMULI_SIGHT, other );

   if ( other->isSubclassOf( Player) )
      {
      AddStateFlag( STATE_FLAG_TOUCHED_BY_PLAYER );
      }

	}

Actor *GetActor (	const str &actor_name )
	{
	Actor* testActor;
	int i;

	for ( i = 1; i <= SleepList.NumObjects(); i++ )
		{
		testActor = (Actor*)SleepList.ObjectAt( i );
		if (testActor->targetname == actor_name)
			return testActor;
				
		}		

	for ( i = 1; i <= ActiveList.NumObjects(); i++ )
		{
		testActor = (Actor*)ActiveList.ObjectAt( i );
		if (testActor->targetname == actor_name)
			return testActor;

		}
	
	return NULL;
	}

void Actor::SetTurretMode(	Event *ev )
	{
	qboolean tmode;

	if (ev->NumArgs() > 0 )
		tmode = ev->GetBoolean( 1 );
	else
		tmode = true;

	SetActorFlag( ACTOR_FLAG_TURRET_MODE , tmode );
	}

void Actor::SetOnDamageThread( Event *ev )
	{
	ondamage_thread = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		ondamage_threshold = ev->GetInteger( 2 );
	}

void Actor::SetTimeBetweenSleepChecks( Event *ev )
{
	timeBetweenSleepChecks = ev->GetFloat( 1 );
}

void Actor::DebugStates( Event *ev )
	{
	int state = ev->GetInteger( 1 );

	if ( state >= MAX_DEBUG_TYPES )
		return;

	showStates = ( stateDebugType_t )ev->GetInteger( 1 );
	}
