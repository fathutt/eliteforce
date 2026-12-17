---
id: "MIG-04"
title: "Вынести saberTrail_t из playerState_t/сейва в клиентский ring-buffer"
status: completed
effort: s
tags: ["mig", "миграция"]
phase: "m06-fx-atmo"
completed_at: 2026-12-17
---

## Задача
Убрать saberTrail_t из playerState_t и сейва (DF3_SAVE_FORMAT_VERSION +1), заменить new CTrail каждые 2 мс клиентским ring-buffer на клинок
- **§:** ф6
- **Источник:** роадмап §5.5
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными
- **Файл:** src/game/common/cgame/cg_players.cpp, src/core/q_shared.h

## Заметки
- Убирает new CTrail каждые 2 мс и рендер-состояние saberTrail_t из playerState_t, то есть из сейва
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_players.cpp:6938 "if ( cg.time > saberTrail->lastTime + 2 && saberTrail->inAction ) // 2ms" и :6978 "CTrail *fx = new CTrail;"; состояние трейла лежит в playerState — cg_players.cpp:6925 "saberTrail_t *saberTrail = &client->ps.saber[saberNum].blade[bladeNum].trail;", code/qcommon/q_shared.h:905,922. В reType есть только RT_SABER_GLOW (tr_types.h:119), отдельного RT_SABER нет.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: new CTrail каждые 2 мс, saberTrail_t в playerState (то есть в сейве — по AST-15 его можно менять), RT_SABER нет. Блокер MIG-06 открыт.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «9. по остальному ок»): снят лишний блокер MIG-06; разбито на MIG-04 (S, вынос saberTrail_t) -> MIG-19 (M, RT_SABER и снос RT_SABER_GLOW).
- 17.12: saberTrail_t удалён из playerState_t::saber[].blade[], gclient_t и сейва (DF3_SAVE_FORMAT_VERSION 36->37); per-2ms new CTrail заменён клиентским кольцевым буфером df3::SaberTrailRing / SaberTrailStore в cg_saber_trail.h (+ saber_trail_test).
