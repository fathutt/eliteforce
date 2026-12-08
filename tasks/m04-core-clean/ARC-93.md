---
id: "ARC-93"
title: "Убрать CS_* configstrings (265 вхождений) после сноса сетевого слоя"
status: pending
effort: m
tags: ["arc"]
phase: "m04-core-clean"
dependencies: ["ENG-10"]
---

## Задача
Заменить 265 вхождений CS_* и MAX_CONFIGSTRINGS типизированными структурами состояния после ENG-10 (BSP-хвост sv_world вынесен в ARC-95, хардкоды Q3_Interface вливаются в ICA-11/ICA-09)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/server/{sv_init,sv_world,sv_game}.cpp, src/game/common/sim/Q3_Interface.cpp
- **Источник кода:** ours
- **Блокер:** ENG-10

## Заметки
- 07.12 (аудит проход 2): после ENG-10 и WLD-07 убрать сетевой индекс ресурсов MAX_CONFIGSTRINGS/CS_*, привязку sv_world.cpp к worldSector_t/CM_LeafCluster и вычистить ретейл-хардкоды Q3_Interface.cpp (jaden_male->jaden_fmle, boba/jetsp, sound/weapons/change.wav, cvar_* бэкдор).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): разбито по разным блокерам — sv_world.cpp вынесен в ARC-95 (S), хардкоды Q3_Interface вливаются в ICA-11/ICA-09.
