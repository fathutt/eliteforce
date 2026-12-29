---
id: "GAME-05"
title: "Шаг 5 модернизации fgame: снос мёртвого кода, Holomatch MP и неиспользуемого C"
status: completed
effort: l
tags: ["game", "fgame"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 5 модернизации fgame: удаление мёртвых заголовков/модулей (7 сиротских .h, bg_misc.c, shared/qcommon/output.{h,cpp}), вырезание редактора soundman.cpp (~1580 LOC), зачистка остатков Holomatch MP/BotLib и неиспользуемых C-функций в q_math.c/q_shared.c
- **Файл:** src/game/fgame/game/, src/game/fgame/shared/qcommon/, src/game/fgame/CMakeLists.txt

## Заметки
- 29.12: удалены 11 мёртвых файлов (7 сиротских .h, bg_misc.c, shared/qcommon/output.{h,cpp}, q_mathsys.c свёрнут в q_math.c), редактор soundman.cpp, 15 MP-классов powerups, MP-старты/MultiplayerItem/чат-команды/bot-поля, 15 #if 0, 24 CGAME_DLL/DEDICATED/UI_LIB, неиспользуемые функции q_math.c/q_shared.c (-9,146 net LOC). 10/10 EF1 + 10/10 EF2 worlds PASS, ef_asset_audit PASS, 153/153 ctest PASS, hz_server_test PASS, 7/7 CI gates PASS.
