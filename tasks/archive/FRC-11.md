---
id: "FRC-11"
title: "RPG-слой Этап 2: перки (3->4 слота) на g_* cvar, NG+ Чистота клинка и Workbench в JO"
status: completed
effort: m
tags: ["frc"]
phase: "m10-remaster-ja"
completed_at: 2026-12-18
---

## Задача
Переупаковать существующие g_* cvar в сбалансированные боевые перки с компромиссом +/- (слоты 3->4: g_saberAutoBlocking, g_saberAnimSpeed/g_saberMoveSpeed, урезанные undying/notarget, g_knockback, g_gravity/g_speed, g_saberLockRandomNess, g_saberPickuppableDroppedSabers, g_saberRestrictForce; без голых god/noclip/give all). Добавить NG+ модификатор Чистота клинка (на g_saberRealisticCombat + g_dismemberment без g_saberDamageCapping; g_saberMoreRealistic удалён в UI-05). Вынести кастомизацию меча (UI-64) на вкладку Workbench и открывать её в JO после Долины Джедаев.
- **Источник:** screenplay-to-engine-tasks.md (17.12, P2 #9); DF-Shared-RPG-Layer.md
- **Файл:** src/game/common/sim/, src/ui/rml/, assets/rml/

## Заметки
- 17.12: FRC-05/FRC-06 (5 сил JA в JO + JKX_ForceSideOf) и UI-64 (выбор рукояти/цвета в JO/JA) уже закрыты.
- 18.12: 3a70702b - 10 сбалансированных боевых перков класса A (3->4 слота на мидпойнте или за 5 секретов) поверх игровых механик без порчи cvar карт; NG+ модификаторы Чистота клинка и Тёмное отражение (разблокировка g_campaignCleared в SET_CLOSINGCREDITS); живая вкладка Workbench в datapad.rml (рукоять + цвет клинка в JO после Долины Джедаев и в JA, WP_SaberLoadParms + живой WP_SetSaber).
