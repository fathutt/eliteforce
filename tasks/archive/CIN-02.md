---
id: "CIN-02"
title: "Боковые полосы: сузить cg.refdef до 16:9"
status: completed
effort: s
tags: ["cin", "кадр"]
phase: "m07-physics-play"
completed_at: 2026-12-15
---

## Задача
Боковые полосы: сузить cg.refdef до 16:9
- **§:** 2.1
- **Источник:** решение
- **Источник кода:** МЕЛКАЯ, ИСТОЧНИК НЕ НУЖЕН 08.09: сужение cg.refdef до 16:9 — правка нескольких строк, поиск источника дороже работы
- **Файл:** src/game/common/cgame/cg_camera.cpp; src/game/common/cgame/cg_view.cpp

## Заметки
- Меняет вьюпорт и FOV, а не рисует поверх
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Боковые полосы появились, но сделаны именно тем способом, который заметка отвергала — рисованием поверх (CG_FillRect), а не сужением cg.refdef и пересчётом FOV. Остаток задачи — смена подхода, а не появление полос. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_camera.cpp:1371-1374 "if ( bSides ) { const float bar = sideBar * progress; CG_FillRect( 0, 0, bar, height, modulate ); CG_FillRect( width - bar, 0, bar, height, modulate ); }"; то же в games/jo/cgame/cg_camera.cpp:1240-1242. cg.refdef при этом не трогается.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Сверка 27.08: полосы сделаны рисованием поверх (CG_FillRect в cg_camera.cpp обеих игр), а задача — сужение cg.refdef и FOV; остаток точно назван. Проверяется состоянием (ширина refdef), не кадром.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S (~30 LOC после объединения cgame в common/cgame/).
- 15.12: CG_CalcVrect сужает сам cg.refdef до 16:9 на ультрашироких экранах в катсценах до CG_CalcFOVFromX (через ComputeLetterboxViewport), commit 4da7665a.
