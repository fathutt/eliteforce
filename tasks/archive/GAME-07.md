---
id: "GAME-07"
title: "Шаг 7 модернизации fgame: ноль предупреждений Clang -Wall -Wextra и MSVC /W3"
status: completed
effort: l
tags: ["game", "fgame"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 7 модернизации fgame: приведение Lexer::Expect к const char*, исправление -Wignored-qualifiers, -Wunused-parameter и оставшихся предупреждений Clang/MSVC, полное снятие 16 флагов -Wno-*, -Wno-error, /Zc:strictStrings- и /wd* в fgame и тестах
- **Файл:** src/game/fgame/CMakeLists.txt, src/game/fgame/game/, tests/CMakeLists.txt

## Заметки
- 29.12: сняты все 16 флагов -Wno-* и 16 флагов /wd* + /Zc:strictStrings- с hazard_game, -Wno-error с hazard_server_host, и -Wno-*/-Wno-error с hz_server_test/fgame_*_test; исправлены Lexer::Expect(const char*), -Wignored-qualifiers (69), -Wunused-parameter (1003), -Wreorder-ctor (13), -Wsign-compare (16), -Wswitch (11), -Wunused-variable (18), -Wunused-but-set-variable (31), -Wnull-conversion (5), -Wdeprecated-copy (2), -Wmissing-declarations, -Wmissing-field-initializers, -Wmissing-braces, -Wparentheses, и 23 MSVC /W3 C4267/C4244. Clang -Wall -Wextra: 0 warnings, MSVC /W3: 0 warnings, 154/154 ctest PASS, hz_server_test PASS, 7/7 CI gates PASS.
