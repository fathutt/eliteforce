---
id: "ARC-98"
title: "Поднять MAX_SNAPSHOT_ENTITIES до 4096, убрать 32 КБ touchlist со стека в"
status: pending
effort: m
tags: ["arc", "сервер"]
phase: "m09-dist-release"
---

## Задача
Поднять MAX_SNAPSHOT_ENTITIES до 4096, убрать 32 КБ touchlist со стека в SV_AreaEntities и перевести скан видимых сущностей снэпшота с линейного перебора на пространственный BVH/октодерево
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** src/core/q_shared.h; src/server/sv_snapshot.cpp; src/server/sv_world.cpp
- **Источник кода:** ours

## Заметки
- 18.12 (Аудит #3 P1): готовит движок к плотным ремастер-сценам и большим склеенным локациям без лимита 1024/2048 сущностей и риска переполнения стека.
