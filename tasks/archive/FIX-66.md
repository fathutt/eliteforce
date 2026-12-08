---
id: "FIX-66"
title: "OpenJK#852: Force Lightning и Force Drain в JO должны останавливаться стенами"
status: cancelled
effort: s
tags: ["fix", "геймплей"]
phase: "7 Геймплей"
cancelled_at: 2026-12-08
---

## Задача
OpenJK#852: Force Lightning и Force Drain в JO должны останавливаться стенами
- **Источник:** Аудит 29.11 (DF3-Audit-2026-11 / DF3-Backlog-Audit-2026-11)
- **Файл:** src/game/jo/game/w_force.cpp
- **Источник кода:** ours

## Заметки
- 30.11 (N13, вынесено из закрытой RG-26): СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да». В JA исправлено, в JO Force Lightning/Drain проходят сквозь стены (OpenJK#852). Проверить трассировку луча/разведение с ARC-03.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач): «закрываем»): w_force.cpp в SP не существовал, геймплейный LOS-трейс MASK_SHOT уже единый в wp_saber.cpp для JA и JO.
