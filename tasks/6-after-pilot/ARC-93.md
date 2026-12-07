---
id: "ARC-93"
title: "Убрать CS_* configstrings, BSP-хвост sv_world и хардкоды Q3_Interface"
status: pending
effort: l
tags: ["arc"]
phase: "7 Геймплей"
---

## Задача
Убрать CS_* configstrings, BSP-хвост sv_world и хардкоды Q3_Interface
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/server/{sv_init,sv_world,sv_game}.cpp, src/game/common/sim/Q3_Interface.cpp
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): после ENG-10 и WLD-07 убрать сетевой индекс ресурсов MAX_CONFIGSTRINGS/CS_*, привязку sv_world.cpp к worldSector_t/CM_LeafCluster и вычистить ретейл-хардкоды Q3_Interface.cpp (jaden_male->jaden_fmle, boba/jetsp, sound/weapons/change.wav, cvar_* бэкдор).
