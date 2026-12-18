---
id: "SAV-22"
title: "Forward-compatible миграция сейвов между минорными версиями"
status: pending
effort: s
tags: ["sav", "сейв"]
phase: "m09-dist-release"
---

## Задача
Forward-compatible миграция сейвов между минорными версиями DF3_SAVE_FORMAT_VERSION и сохранение тумана войны автокарты (MAP-04) внутри сейва
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** src/server/sv_savegame.cpp; src/ui/rml/cl_rml_map.cpp; tools/ci/check_saveformat.py
- **Источник кода:** ours

## Заметки
- 18.12 (Аудиты #1/#3 P2): сейчас любой бамп DF3_SAVE_FORMAT_VERSION ломает старые сейвы, а посещённые клетки MAP-04 теряются после загрузки сейва.
