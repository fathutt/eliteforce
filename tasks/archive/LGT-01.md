---
id: "LGT-01"
title: "M8 (Фаза 2): лёгкий авто-PBR по эвристикам, пакетный ребейк света df3bake"
status: completed
effort: xl
tags: ["lgt", "свет"]
phase: "m08-light-release"
completed_at: 2026-12-25
---

## Задача
M8 (Фаза 2): лёгкий авто-PBR по эвристикам, пакетный ребейк света df3bake (LITS + биомы), калибровка IBL/KTX2, сквозная регрессия обеих кампаний и релиз 1.0
- **Источник:** SCOPE.md / PORT_NOTES.md (СЛОВО ВЛАДЕЛЬЦА 25.12)

## Заметки
- 25.12: Завершён финальный пасс света, авто-PBR и регрессии обеих кампаний (M8): (1) эвристический авто-PBR tools/migrate/ef_auto_pbr.py (+ test_ef_auto_pbr.py) усилил 2 472 материала (1 147 EF2 + 1 325 EF1: roughness, specular_reflectance, glow на LCARS/лампах/плазме без ручного арта); (2) пакетный ребейк света df3bake (tools/migrate/ef_batch_bake.py) запек 141/141 карт обеих игр (72 EF2 + 69 EF1, 0 провалов) с HDR lightmaps, directional deluxe, HDR lightgrid и GPU SKY-12 IBL; (3) поправлены widescreen-координаты 2D-леттербокса и screen-blend в cg_main.cpp (16:9 + 21:9); (4) сквозная регрессия: 145/145 ctest, 71/71 EF2 SP карт PASS, 68/68 EF1 SP карт PASS, живые Vulkan-кадры с 0 утечек Vulkan.
