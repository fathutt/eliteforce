---
id: "MIG-18"
title: "Снять 24 временных хука ретейла JO (TODO(MIG-*)) и включить каты/пинки в JO"
status: completed
effort: m
tags: ["mig"]
phase: "m06-fx-atmo"
completed_at: 2026-12-17
---

## Задача
Удалить оставшиеся 24 временных хука TODO(MIG-*) (19 AMG-03 + 5 ARC-12: PM_HasAnimation, JO defaults/animsounds в g_game_hooks.h, своп пистолетов, Game_AllowJediKataAndKick) после миграции JO-данных; анимации _humanoid уже лежат в data/shared/ (1568 клипов)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 06.12 (сверка B1-DATA)
- **Файл:** src/game/jo/sim/g_game_hooks.h; src/game/jo/sim/game_defs.h; src/game/jo/cgame/cg_game_tables.h; src/game/common/sim/
- **Источник кода:** ours

## Заметки
- 06.12 (перенесено из AMG-03 по согласованию с владельцем в B1-DATA, чтобы не сломать живой ретейл JO до D2/B2-DFO): после перевода данных JO (NPCs, .sab, animsounds -> animevents, _humanoid в .dfo 2.0) на единый формат DF3 снять все 21 временный хук TODO(MIG-*/AMG-03) и 5 TODO(MIG-*/ARC-12) в jo/sim/{g_game_hooks.h,jo_animsounds.cpp,game_defs.h}, jo/cgame/cg_game_tables.h, и гарды PM_HasAnimation в common/sim/{bg_pangles,bg_panimate,bg_pmove,wp_saber}.cpp (BOTH_DODGE_HOLD_*, BOTH_STABDOWN, BOTH_PULL_IMPALE_*, BOTH_WIND, BOTH_A1/A2/A3_SPECIAL, BOTH_A7_KICK_*, BOTH_ATTACK11, BOTH_FORCE_2HANDEDLIGHTNING*, BOTH_FORCEWALLREBOUND_*, BOTH_FORCEWALLRUNFLIP_*, BOTH_FORCELONGLEAP_*, BOTH_GETUP_*, BOTH_LK_S_S_*, BOTH_FLIP_HOLD7, BOTH_FLIP_LAND, BOTH_KYLE_GRAB) и пересмотреть Game_AllowJediKataAndKick.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач), ARC-37: «разрешаем»): в JO разрешаем каты/пинки из JA (Game_AllowJediKataAndKick убрать); снят закрытый MDL-05 и удалённый jo_animsounds.cpp; забирает JO-данные/PM_HasAnimation из ARC-92.
- 17.12: Сняты все 24 временных хука TODO(MIG-*) и Game_AllowJediKataAndKick (по решению владельца 08.12 ARC-37 в JO включены каты и пинки): удалены все 10+ JO-гардов PM_HasAnimation в bg_pangles.cpp, bg_panimate.cpp, bg_pmove.cpp и wp_saber.cpp (_humanoid унифицирован в data/shared/), удалены все 5 хуков свопа пистолетов (DF3_WPTABLE_*, Game_NpcPistolWeapon, Game_NpcCanonicalWeapon, Game_BryarDamageWeapon, Game_BryarMissileWeapon, свопы в g_weaponLoad_table.h и g_itemLoad.cpp), удалены 9 хуков JO-данных (Game_NpcRemoteType, Game_NpcPrecacheSaberModel, Game_NpcInitRetailDefaults, Game_InitDefaultSaber, Game_UsePmoveFootsteps, Game_HasForceHeal2Effect, CG_PlayFirstPersonAnimEvents, 8 макросов DF3_FX_*, NPC-ветка Game_InitForcePowersDefaults). В data/jo/ (с бэкапом pre-mig18-2026-12-17) добавлены data/jo/template/sabers/jo_sabers.dfscript (7 мечей JO), пополнены 28 NPC и remote_sp в data/jo/template/npcs/npcs.dfscript, унифицированы слоты/теги пистолетов в weapons/items.dfscript и ns_streets/enter_bar.dfscript, разложены 9 канонических эффектов в data/jo/effect/{sparks,saber,misc,force,chunks,explosions}/ и мигрирован kyle/animevents.cfg. В src/ осталось 0 TODO(MIG-*).
