---
id: "GAME-01"
title: "Шаг 1 зачистки 255k LOC SDK 2003 года (src/game/fgame/)"
status: completed
effort: l
tags: ["game", "игровая-логика-(fgame)"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Шаг 1 зачистки 255k LOC SDK 2003 года (src/game/fgame/): снос остатков MP/BotLib (botmenudef, multiplayerArena/Item/Team, 201 заглушка multiplayerManager), финальный снос мёртвого кода 64x64 PathManager/MapCell, снятие /W0 на MSVC и сокращение 29 -Wno-* на Clang с включением реальных проверок (-Wreturn-type, -Wformat, -Wuninitialized)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «расскажи подробнее про 255k LOC игровой логики и сюжетный SDK 2003 года. я за то, чтобы их разобрать и привести в порядок»; «ок - сделаем так для начала»

## Заметки
- 28.12: закрыт шаг 1 зачистки 255k LOC fgame (commits 87ca9605, e4975819, f35a17ab): удалены 13 мёртвых MP/BotLib-файлов (ef2_sp_stubs, botmenudef, syn.h, mp_*.hpp) и все 201 ветки multiplayerManager + вызовы BotLib (-3502 LOC); удалена мёртвая 64x64 сетка MapCell, .pth I/O и O(N^2) граф из navigate.{h,cpp} и actor.cpp (-1259 LOC); сняты /W0 на MSVC (переведено на /W3 + /we4715) и 13 флагов подавления Clang (вкл. 6 GCC-only и 8 масок реальных багов) — пойманы и исправлены реальные баги 2003 года: переполнение стека sprintf в Player::forceTimeScale, '/0' вместо '\0' в q_shared.c, 2 format-string уязвимости (class.cpp/listener.cpp), 2 memset поверх vtable type_t (compiler.cpp/program.cpp), UB delete[] (void*) в listener.cpp, misleading indentation в player.cpp и битый !& в interpreter.cpp. 157/157 ctest, все CI-гейты и Windows MSVC /W3 PASS.
