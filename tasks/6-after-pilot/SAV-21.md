---
id: "SAV-21"
title: "Типизированная схема сейвов вместо сырого дампа структур и save_field_t"
status: pending
effort: l
tags: ["sav"]
phase: "1 Фундамент"
---

## Задача
Типизированная схема сейвов вместо сырого дампа структур и save_field_t
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/game/common/sim/g_savegame.cpp, src/server/sv_savegame.cpp, src/game/common/icarus/
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): g_savegame.cpp (1414 стр.) и sv_savegame.cpp (1305 стр.) дампят сырые байты gentity_t/gclient_t/gNPC_t/Vehicle_t/level_locals_t и фиксят 81 указатель через FOFS/CLOFS/NPCOFS/VHOFS. Заменить на явную версионированную сериализацию полей.
