---
id: "GAME-04"
title: "Шаг 4 модернизации fgame: критические UB, ODR и баги логики 2003 года"
status: completed
effort: m
tags: ["game", "fgame"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 4 модернизации fgame: исправление критических UB, ODR-конфликтов и живых багов логики 2003 года (Class::operator new/delete в NDEBUG, G_Error, EventVar copy ctor, Event::Archive, удаление дублей game/Gameplay*.h, 16 багов логики/virtual/bounds и 27 нелегальных inline в .cpp, red-to-green fgame_core_ub_test)
- **Файл:** src/game/fgame/game/, src/game/fgame/shared/qcommon/gameplaydatabase.cpp, tests/fgame_core_ub_test.cpp

## Заметки
- 29.12: выровнен Class::operator new/delete в NDEBUG (16 байт + null guard + BuildResponseList new Response*[]()), G_Error -> thread_local буфер, EventVar copy/assign с stringValue/vectorValue, Event::Archive(returntype), ODR teammateroster.cpp + удалены 3 дубля Gameplay*.h, исправлены логические/виртуальные/граничные баги и 27 inline в .cpp. fgame_core_ub_test PASS, 153/153 ctest PASS, hz_server_test PASS.
