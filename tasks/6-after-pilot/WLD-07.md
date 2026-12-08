---
id: "WLD-07"
title: "Нативный рендер-мир .dfw и коллизия BVH без world_t, tess и clipMap_t"
status: pending
effort: l
tags: ["wld"]
phase: "4 Рендер"
---

## Задача
Нативный рендер-мир .dfw и коллизия BVH без world_t, tess и clipMap_t
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/render/vulkan/tr_dfw.cpp, src/core/cm_dfw.cpp, src/render/vulkan/tr_bsp.cpp
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#2). Убрать эмуляцию world_t/msurface_t/srfTriangles_t и CPU-tess на .dfw, загружать кластеры напрямую в GPU VBO/IBO с PVS/BVH и IBL-пробами; заменить набивку clipMap_t и 11-плоскостную призму ColMesh в cm_dfw.cpp на нативный BVH по convex hulls + triangle meshes. Снос tr_bsp.cpp/cm_load BSP — после PIL-03.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «коллизии пока оставляем, переведем после пилота»): после пилота D1 перевести collision.src (браши) в collision.glb (именованные объёмы solid/water/playerclip/submodel_*) и убрать браш-путь.
