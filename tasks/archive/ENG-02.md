---
id: "ENG-02"
title: "Синк DF3 ENG-50..54 (скиннинговое ядро следов от выстрелов на DFO + интеграция в"
status: completed
effort: m
tags: ["eng", "движок-/-рендер-/-физика"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Синк DF3 ENG-50..54 (скиннинговое ядро следов от выстрелов на DFO + интеграция в R_AddDfoSurfaces/ef2_cgame, рассеяние выстрелов в тумане, фиксы Jolt-рэгдоллов, декалей и теней)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «посмотри еще обнову от df3: добавилось скиннинговое ядро следов от выстрелов» / «забираем»

## Заметки
- 28.12: перенесены DF3 ENG-50..54 (18921590..4a38442f, GPLv2-only) и нативно подключено скиннинговое ядро следов от выстрелов (ENG-54) в R_AddDfoSurfaces + ef2_cgame (blastmark2 + остывающий assaultmark-glow на живых персонажах и Jolt-рэгдоллах), добавлен тест TestEng02DirectPoseSkinMatricesGore, закрыт VUID-07904 на TYPE_LIQUID; 153/153 ctest + live Vulkan validation (0 VUID, 0 leaks), commit 20da4763
