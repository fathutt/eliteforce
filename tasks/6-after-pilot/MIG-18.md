---
id: "MIG-18"
title: "Снять 21 временный хук ретейла JO и перенести недостающие анимации _humanoid JO"
status: pending
effort: m
tags: ["mig"]
phase: "3 Данные"
dependencies: ["MDL-05"]
---

## Задача
Снять 21 временный хук ретейла JO и перенести недостающие анимации _humanoid JO
- **Блокер:** MDL-05
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 06.12 (сверка B1-DATA)
- **Файл:** src/game/jo/sim/g_game_hooks.h, src/game/jo/sim/jo_animsounds.cpp, src/game/jo/sim/game_defs.h, src/game/jo/cgame/cg_game_tables.h, src/game/common/sim/{bg_pangles,bg_panimate,bg_pmove,wp_saber}.cpp
- **Источник кода:** ours

## Заметки
- 06.12 (перенесено из AMG-03 по согласованию с владельцем в B1-DATA, чтобы не сломать живой ретейл JO до D2/B2-DFO): после перевода данных JO (NPCs, .sab, animsounds -> animevents, _humanoid в .dfo 2.0) на единый формат DF3 снять все 21 временный хук TODO(MIG-*/AMG-03) и 5 TODO(MIG-*/ARC-12) в jo/sim/{g_game_hooks.h,jo_animsounds.cpp,game_defs.h}, jo/cgame/cg_game_tables.h, и гарды PM_HasAnimation в common/sim/{bg_pangles,bg_panimate,bg_pmove,wp_saber}.cpp (BOTH_DODGE_HOLD_*, BOTH_STABDOWN, BOTH_PULL_IMPALE_*, BOTH_WIND, BOTH_A1/A2/A3_SPECIAL, BOTH_A7_KICK_*, BOTH_ATTACK11, BOTH_FORCE_2HANDEDLIGHTNING*, BOTH_FORCEWALLREBOUND_*, BOTH_FORCEWALLRUNFLIP_*, BOTH_FORCELONGLEAP_*, BOTH_GETUP_*, BOTH_LK_S_S_*, BOTH_FLIP_HOLD7, BOTH_FLIP_LAND, BOTH_KYLE_GRAB) и пересмотреть Game_AllowJediKataAndKick.
