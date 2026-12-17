---
id: "SAV-21"
title: "Убрать 5 таблиц save_field_t (80 FOFS) и хак (gclient_t*)-2 из сейва"
status: completed
effort: m
tags: ["sav"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Убрать 5 таблиц save_field_t с мутацией указателей по offsetof (g_savegame.cpp:49-185) и хак (gclient_t*)-2, передав типизированный индексер строк/сущностей напрямую в существующие 46 sg_export/sg_import
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/game/common/sim/g_savegame.cpp
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): g_savegame.cpp (1414 стр.) и sv_savegame.cpp (1305 стр.) дампят сырые байты gentity_t/gclient_t/gNPC_t/Vehicle_t/level_locals_t и фиксят 81 указатель через FOFS/CLOFS/NPCOFS/VHOFS. Заменить на явную версионированную сериализацию полей.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): 46 структур уже сериализуются по полям через sg_export/sg_import; урезано до M.
- 17.12: Eliminated all 5 save_field_t offsetof tables, fields.h, global strList/STRG flood, and (gclient_t*)-2 sentinel hack; added typed inline SavedGameHelper::write_string/read_string and df3::save_codec::* indexers called directly from sg_export/sg_import; deleted SavedGameHelper::PointerTag (making raw pointer serialization a compile error); bumped DF3_SAVE_FORMAT_VERSION 40->41.
