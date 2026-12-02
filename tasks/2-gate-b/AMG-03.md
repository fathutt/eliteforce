---
id: "AMG-03"
title: "Первый вертикальный срез data/"
status: pending
effort: l
tags: ["amg", "данные"]
phase: "3 Данные"
dependencies: ["FMT-10"]
---

## Задача
Первый вертикальный срез data/: PNG + .dfm через корень VFS до pk3 (решено владельцем 26.10)
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #12
- **Блокер:** FMT-10

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #12: серьёзность критично; зона данные; доказательство: 0 загрузчиков [П]; связано: AMG-01, MDL-04/05.
- СЛОВО ВЛАДЕЛЬЦА 26.10 (развилка 4, судьба data/): «первый вертикальный срез».
- 30.11 (REG-CLEAN): СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да». Решено: первый вертикальный срез data/ идет строго после FMT-10 (единая раскладка).
- 02.12 (из ARC-03c, СЛОВО ВЛАДЕЛЬЦА 02.12 «главное, потом не забыть сделать нормально»): при переводе данных JO на единый формат DF3 снять 7 временных хуков совместимости с ретейлом JO, помеченных TODO(MIG-*/AMG-03) и TODO(MIG-*/ARC-12): в src/game/jo/game/g_game_hooks.h (Game_NpcPistolWeapon, Game_NpcCanonicalWeapon, Game_NpcRemoteType "remote"->"remote_sp", Game_NpcPrecacheSaberModel, Game_NpcInitRetailDefaults для saber/FP_*/altFire, Game_AnimSetKeyByModel/Game_LoadAnimSounds для _humanoid animsounds.cfg) и в src/game/jo/game/jo_cgame_bridge.cpp (CG_ParseAnimationSndFile).
- 02.12 (из ARC-03d, СЛОВО ВЛАДЕЛЬЦА 02.12 «анимацию в Изгоя надо добавить» + принцип стилей платформы): при переводе _humanoid Изгоя на единые данные DF3 добавить недостающие анимации (сейчас закрыты безопасными гардами PM_HasAnimation с пометкой TODO(MIG-*/AMG-03) в common/game/bg_pangles.cpp и common/game/bg_panimate.cpp): BOTH_DODGE_HOLD_{FL,FR,BL,BR,L,R}, BOTH_STABDOWN, BOTH_PULL_IMPALE_{STAB,SWING}, BOTH_WIND, а также BOTH_A1/A2/A3_SPECIAL и BOTH_A7_KICK_* (после добавления снять гарды и пересмотреть Game_AllowJediKataAndKick в AI_Jedi.cpp — одноручные приёмы заработают автоматически).
