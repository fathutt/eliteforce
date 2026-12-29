---
id: "GAME-08"
title: "Шаг 8 модернизации fgame: Morpheus VM, пул Event и укрепление Archiver"
status: completed
effort: l
tags: ["game", "fgame"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 8 модернизации fgame: замена strict-aliasing кастов в Morpheus VM на std::bit_cast/memcpy и проверки границ, снятие Debug assert(0) при >6000 Event, кросс-ОС фикс-ширинные типы и O(N) таблица классов в Archiver, замена 24 ArchiveRaw дампов, ARCHIVE_USE_TYPES и SAVEGAME_VERSION=9, red-to-green fgame_vm_archive_test
- **Файл:** src/game/fgame/game/{program,interpreter,listener,archive,g_main}*, tests/fgame_vm_archive_test.cpp

## Заметки
- 29.12: Morpheus VM std::bit_cast и проверки границ, типизированный пул Event без assert(0), Archiver с фикс-ширинными типами/O(N) таблицей/проверкой длин/fixup-индексов, удалены все 24 ArchiveRaw, включён ARCHIVE_USE_TYPES, SAVEGAME_VERSION=9; fgame_vm_archive_test, hz_server_test и 155/155 ctest зелёные
