---
id: "GAME-06"
title: "Шаг 6 модернизации fgame: консолидация str, Container<T>, Stack<T>, va() и Quat"
status: completed
effort: m
tags: ["game", "fgame"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 6 модернизации fgame: устранение 14 небезопасных strncpy (check_strings.py), self-assignment/move в str, Rule-of-3/bounds/std::sort в Container<T>, замена Stack<T> на std::vector и удаление stack.h, 8-слотовый va(), слияние shared/qcommon/quaternion.h в единый Quat, red-to-green fgame_string_container_test
- **Файл:** src/game/fgame/game/{str.h,str.cpp,container.h,q_shared.c,CameraPath.h}, tests/fgame_string_container_test.cpp

## Заметки
- 29.12: устранены все 10 strncpy в fgame (вкл. str::snprintf и Com_sprintf), ~99 bare atof -> Q_atof/strtof, 8 strlen()-k; str (self-assign + noexcept move); Container<T> (deep copy + noexcept move, удалён UB Sort, bounds check AddressOfObjectAt, геометрический рост InsertObjectAt, обновлены Archive); Stack<PathNode*> -> std::vector и удалён stack.h; 8-слотовый va() в q_shared.c; shared/qcommon/quaternion.h влит в Quat (vector.h) и удалён. fgame_string_container_test PASS, 154/154 ctest PASS, hz_server_test PASS, check_strings.py PASS, 7/7 CI gates PASS.
