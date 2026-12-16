---
id: "WLD-07"
title: "Перевести коллизию .dfw на нативный BVH по collision.glb без clipMap_t"
status: completed
effort: m
tags: ["wld"]
phase: "m02-world-maps"
completed_at: 2026-12-16
---

## Задача
Перевести cm_dfw.cpp на нативный BVH-трассер по convex hulls и triangle meshes из collision.glb, снести набивку clipMap_t и 11-плоскостные призмы после PIL-03
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/render/vulkan/tr_dfw.cpp, src/core/cm_dfw.cpp, src/render/vulkan/tr_bsp.cpp
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#2). Убрать эмуляцию world_t/msurface_t/srfTriangles_t и CPU-tess на .dfw, загружать кластеры напрямую в GPU VBO/IBO с PVS/BVH и IBL-пробами; заменить набивку clipMap_t и 11-плоскостную призму ColMesh в cm_dfw.cpp на нативный BVH по convex hulls + triangle meshes. Снос tr_bsp.cpp/cm_load BSP — после PIL-03.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «коллизии пока оставляем, переведем после пилота»): после пилота D1 перевести collision.src (браши) в collision.glb (именованные объёмы solid/water/playerclip/submodel_*) и убрать браш-путь.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): рендер-мир VBO/IBO вынесен в WLD-08 (M); в WLD-07 оставлена нативная коллизия BVH.
- 16.12: Нативный BVH-трассер DfwClipWorld в src/core/cm_dfw.cpp без набивки clipMap_t (убраны CCMShader, cbrush_t, cbrushside_t, cLeaf_t, cNode_t, leafbrushes, CM_InitBoxHull) и без 11-плоскостных призм (прямой Moller-Trumbore для лучей, точный 13-осевой SAT для swept/stationary AABB с SURFACE_CLIP_EPSILON=0.125); server/ отвязан от cm_local.h; DF3_SAVE_FORMAT_VERSION=36; cm_dfw_test (5 сьютов, red->green) + 15/15 CI полос PASS.
