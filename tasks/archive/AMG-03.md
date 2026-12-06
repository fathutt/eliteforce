---
id: "AMG-03"
title: "Первый вертикальный срез data/"
status: completed
effort: l
tags: ["amg", "данные"]
phase: "3 Данные"
completed_at: 2026-12-06
---

## Задача
Первый вертикальный срез data/: PNG + .dfm через корень VFS до pk3 (решено владельцем 26.10)
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #12

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #12: серьёзность критично; зона данные; доказательство: 0 загрузчиков [П]; связано: AMG-01, MDL-04/05.
- СЛОВО ВЛАДЕЛЬЦА 26.10 (развилка 4, судьба data/): «первый вертикальный срез».
- 30.11 (REG-CLEAN): СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да». Решено: первый вертикальный срез data/ идет строго после FMT-10 (единая раскладка).
- 02.12 (из ARC-03c, СЛОВО ВЛАДЕЛЬЦА 02.12 «главное, потом не забыть сделать нормально»): при переводе данных JO на единый формат DF3 снять 7 временных хуков совместимости с ретейлом JO, помеченных TODO(MIG-*/AMG-03) и TODO(MIG-*/ARC-12): в src/game/jo/game/g_game_hooks.h (Game_NpcPistolWeapon, Game_NpcCanonicalWeapon, Game_NpcRemoteType "remote"->"remote_sp", Game_NpcPrecacheSaberModel, Game_NpcInitRetailDefaults для saber/FP_*/altFire, Game_AnimSetKeyByModel/Game_LoadAnimSounds для _humanoid animsounds.cfg) и в src/game/jo/game/jo_cgame_bridge.cpp (CG_ParseAnimationSndFile).
- 02.12 (из ARC-03d, СЛОВО ВЛАДЕЛЬЦА 02.12 «анимацию в Изгоя надо добавить» + принцип стилей платформы): при переводе _humanoid Изгоя на единые данные DF3 добавить недостающие анимации (сейчас закрыты безопасными гардами PM_HasAnimation с пометкой TODO(MIG-*/AMG-03) в common/game/bg_pangles.cpp и common/game/bg_panimate.cpp): BOTH_DODGE_HOLD_{FL,FR,BL,BR,L,R}, BOTH_STABDOWN, BOTH_PULL_IMPALE_{STAB,SWING}, BOTH_WIND, а также BOTH_A1/A2/A3_SPECIAL и BOTH_A7_KICK_* (после добавления снять гарды и пересмотреть Game_AllowJediKataAndKick в AI_Jedi.cpp — одноручные приёмы заработают автоматически).
- 02.12 (из ARC-03f, СЛОВО ВЛАДЕЛЬЦА 02.12): дополнение к временным хукам/гардам совместимости с ретейлом JO (помечены TODO(MIG-*/AMG-03) и TODO(MIG-*/ARC-12), снять при переводе данных JO на единый формат DF3): (1) src/game/jo/sim/jo_animsounds.cpp (переименован из jo_cgame_bridge.cpp после сноса всех 31 заглушек); (2) src/game/jo/sim/g_game_hooks.h: Game_BryarDamageWeapon/Game_BryarMissileWeapon (ARC-12), Game_UsePmoveFootsteps (металлические шаги от 1-го лица до миграции animsounds.cfg -> animevents.cfg), Game_HasForceHeal2Effect (нет effects/force/heal2.efx), Game_InitDefaultSaber (нет .sab в ретейле JO), Game_InitForcePowersDefaults (нет FP_* в NPCs.cfg JO); (3) src/game/jo/sim/game_defs.h: DF3_FX_BLOOD_SPARKS (blood_sparks vs sparks/blood_sparks2), DF3_FX_SABER_CUT (saber_cut vs saber/saber_cut; также проверить pre-existing cg_weapons.cpp:261 и force/force_touch.efx); (4) недостающие анимации в _humanoid/animation.cfg JO (закрыты гардами PM_HasAnimation в common/sim/{bg_pmove,wp_saber}.cpp): BOTH_ATTACK11 (фоллбэк BOTH_ATTACK3 для мин/детпаков), BOTH_FORCE_2HANDEDLIGHTNING*, BOTH_FORCEWALLREBOUND_{FORWARD,BACK,LEFT,RIGHT}, BOTH_FORCEWALLRUNFLIP_{START,END}, BOTH_FORCELONGLEAP_{START,ATTACK,LAND}, BOTH_GETUP_{B,F}ROLL_{F,B,L,R}, BOTH_LK_S_S_{S,T}_SB_1_{W,L}, BOTH_FLIP_HOLD7, BOTH_FLIP_LAND, BOTH_KYLE_GRAB (плюс из ARC-03d: BOTH_A1/A2/A3_SPECIAL, BOTH_A7_KICK_*).
- 06.12, commit a4033491 (СЛОВО ВЛАДЕЛЬЦА 06.12: «1. согласен. и отдельно про папку levelshot и .jpg-и: от скринов уровней мы уже давно отказались, поэтому папка бессмысленна, а .jpg должны были вообще уйти, оставив только .png ... даю добро, стартуем»): реализован первый живой вертикальный срез data/ — R_ImageFindAndRead пробует канонический singular data/ PNG первым выше .pk3, R_FindShader читает <singular(stem)>.dfm через VFS выше shaders/*.shader; df3migrate переведён на @version 1 / @kind dfm, JPEG -> PNG через libjpeg, levelshots/ отбрасываются; внешняя data/ обновлена с бэкапом (temp/df3/backup/data-2026-12-06-b1data/): удалены 78 levelshot, обновлены 3693 .dfm, перекодированы 4885 .jpg -> .png (итог data/: 7586 PNG, 3693 .dfm v1, 0 .jpg, 0 levelshot). Проверено наживую на san: yavin1b rc=0 (105 .dfm, 187 data/ PNG), kejim_post rc=0 (162 .dfm, 373 data/ PNG). Хвост из 21 временного хука ретейла JO вынесен в MIG-18 (после MDL-05).
