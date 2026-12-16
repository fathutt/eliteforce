---
id: "MIG-02"
title: "Сделать рендерерный пул 1024–2048 mesh/depth-projected декалей"
status: completed
effort: m
tags: ["mig", "миграция"]
phase: "m05-render-core"
completed_at: 2026-12-17
---

## Задача
Заменить cg_marks.cpp (MAX_MARK_POLYS=256 + AddPolyToScene) рендерерным кольцевым пулом на 1024–2048 mesh/depth-projected декалей с GPU-затуханием (без кластерных объёмов); статические декали под TILE-01 — меш-декали из Blender в .dfw
- **§:** ф6
- **Источник:** роадмап §5.4
- **Источник кода:** ПРОВЕРЕНО: SomaZ GL2-deferred-wip tr_decals.cpp (GPLv2). Кластеризация декалей — поверх CLF-01
- **Файл:** src/render/vulkan/tr_marks.cpp, src/game/common/cgame/cg_marks.cpp

## Заметки
- cg_marks.cpp: 256 марок, до 2560 вершин, переписываемых на CPU каждый кадр
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_local.h:70-71 "#define MAX_VERTS_ON_POLY 10 / #define MAX_MARK_POLYS 256"; games/ja/cgame/cg_marks.cpp:284 "cgi_R_AddPolyToScene( mp->markShader, mp->poly.numVerts, mp->verts );" в цикле CG_AddMarks с пересчётом modulate по каждой вершине каждый кадр (cg_marks.cpp:259-281).
- 08.09 ПЕРЕОЦЕНКА — ПОВЫСИТЬ: TILE-01: композиция больше не тайлится, декали — основной способ положить уникальное поверх тайлящегося материала.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо (cg_marks.cpp: 256 марок, пересчёт на CPU каждый кадр), повышено по TILE-01; в CLF-01 декали прямо названы несделанной частью.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «5. ...меняем...»): кластерные объёмы под deferred сняты для нашего forward-рендерера; урезано до M.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): снят блокер MIG-15 (достаточно одного метода AddDecal в tr_public.h).
- 16.12: persistent decals moved to renderer RenderDecalPool (2048 decals, 65536 verts, 131072 indices, FIFO eviction) via RE_AddDecal/RE_ClearDecals (REF_API_VERSION 19); cgame cg_markPolys removed; decal_pool_test added.
