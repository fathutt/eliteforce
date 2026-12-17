---
id: "ARC-90"
title: "Удалить мёртвые MP-остатки в src/game/ (CTF-поля, PM_SPECTATOR, dead cmds)"
status: completed
effort: m
tags: ["arc"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Удалить мёртвые MP-остатки в src/game/ (CTF-поля, PM_SPECTATOR, dead cmds)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 03.12: «запиши в реестр» (аудит остатков MP после ARC-03)
- **Файл:** src/game/common/sim/g_shared.h, bg_public.h, bg_pmove.cpp, g_cmds.cpp, cg_event.cpp, cg_scoreboard.cpp, src/game/jo/sim/g_svcmds_jo.cpp
- **Источник кода:** ours

## Заметки
- 03.12 (аудит остатков MP после ARC-03, СЛОВО ВЛАДЕЛЬЦА 03.12): (1) 10 мёртвых Q3 CTF-полей в playerTeamState_t (g_shared.h:474-523, сериализуются в сейв — потребует DF3_SAVE_FORMAT_VERSION +1), ps.ping, clientInfo_t::score, gclient_t::{lastCmdTime,accurateCount,inactivityTime,inactivityWarning} + g_inactivity, FOLLOW_ACTIVE1/2, STAT_CLIENTS_READY, RANK_TIED_FLAG, DEFAULT_SHOTGUN_*, PW_HASTE, нечитаемые PERS_* (localClient и PERS_SCORE увязать с ENG-10); (2) мёртвые PM_SPECTATOR/PM_INTERMISSION/PM_FREEZE в 8 файлах (bg_pmove/bg_pangles/bg_misc/cg_predict/cg_view/cg_weapons/cg_draw); (3) снос мёртвого src/game/jo/sim/g_svcmds_jo.cpp (одна невызываемая ClientForString), SanitizeString/ClientNumberFromString (g_cmds.cpp:100-160), CG_IsFemale/CG_PlaceString (cg_event.cpp:38-82), команды tcmd (cg_consolecmds.cpp:63-74), MoveClientToIntermission/DeathmatchScoreboardMessage (g_local.h), cgs.{dmflags,teamflags,timelimit,maxclients}, cg.timelimitWarnings, ScoreBoardReset/Scoreboard_Draw (cg_scoreboard.cpp), прототипа SP_info_player_intermission. PW_QUAD проверить по AUD-04.
- 03.12 (аудит AI/ботов, СЛОВО ВЛАДЕЛЬЦА 03.12): добавить в чистку src/game/ — пустой say.h (saying_t, 0 использований, инклюдится в NPC.cpp:31 и b_local.h:29), мёртвые прототипы/комменты Bot_InitGame/Bot_Think/Svcmd_Bot_f/G_SquadPathsInit (b_public.h:634-649), пустую заглушку NPC_BSInvestigate (NPC_behavior.cpp:280-432), невызываемые BeamOut/NPC_BSFaceLeader (NPC_behavior.cpp:215,1254-1276), 5 мёртвых функций AI_Default.cpp (NPC_StandIdle/BSRun/BSFace/BSMove/BSShoot:86,217,532,656,684) и NPC_CheckInSolid (NPC.cpp:2331).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): подтверждена M (~98% живо, исчез только DEFAULT_SHOTGUN_*); PERS_SCORE оставить за ENG-10; снос playerTeamState_t бампает сейв.
- 17.12: Removed dead MP/AI leftovers in src/game/: deleted g_svcmds_jo.cpp and say.h, removed playerTeamState_t CTF counters, ps.ping, clientInfo_t::score, gclient_t::lastCmdTime/accurateCount/inactivityTime/inactivityWarning, g_inactivity, FOLLOW_ACTIVE1/2, STAT_CLIENTS_READY, RANK_TIED_FLAG, DEFAULT_SHOTGUN_*, PW_QUAD/PW_HASTE, PM_SPECTATOR/PM_FREEZE/PM_INTERMISSION, write-only PERS_* counters, SanitizeString/ClientNumberFromString, CG_IsFemale/CG_PlaceString, tcmd, Scoreboard_Draw/ScoreBoardReset, cgs.{dmflags,teamflags,timelimit,maxclients}, dead AI/bot stubs; bumped DF3_SAVE_FORMAT_VERSION 39->40.
