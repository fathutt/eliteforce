---
id: "REF-01"
title: "Волна R1: убрать 6.5 МБ memset snapshot_t, сетевой налог SP/LocalLink/16-бит"
status: completed
effort: l
tags: ["ref", "движок-/-производительность"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Волна R1: убрать 6.5 МБ memset snapshot_t, сетевой налог SP/LocalLink/16-бит мышь/CL_AdjustTimeDelta, пространственный индекс ef2_server + хендлы, 1-битный isCrtScreen, фикс QueryCharacterSunVisibility (dfoEntityKey), skipCollision/UB в tr_dfw, CF_CAMERA_CUT_BIT, аудио .ogg/256МБ/async и фикс всех 10 FPS-зависимых багов (every-FX, latch кнопок/прыжка, 1st-person лерп/sway, ragdoll vel, SpringBone, Jolt fixed-step, exp drag, ambient timer)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «1. выкидываем»; «2. делаем отдельную тяжелую волну по настоящей сшивке. единый масштаб берем. возвращаем, геймплей трогаем, запрет сними. во втрой игре враги тоже не шевелятся). агрессивно переводим все катсцены на наш режиссер - все равно будем переделывать их все. эффекты точно заменяем»; «hud ставить только в правую часть экрана и подавать, как данные с визора + хроматические аберрации»

## Заметки
- 28.12: закрыта волна R1 (пространственный индекс ef2_server, удаление 6.5 МБ memset snapshot_t, защёлка кнопок/прыжка, субтиковый 1st-person лерп + liveViewAngles + CF_CAMERA_CUT_BIT, все 10 FPS-багов, 1-битный isCrtScreen, dfoEntityKey в QueryCharacterSunVisibility, skipCollision + фикс UB в tr_dfw, .ogg/256 МБ аудио, pushed->vector, фикс приседа EF1); 155/155 ctest + CI + ASan ef2_server_test + Vulkan, commit a80c91b4
