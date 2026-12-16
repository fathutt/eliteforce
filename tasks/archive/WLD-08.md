---
id: "WLD-08"
title: "Рендерить кластеры .dfw напрямую из GPU VBO/IBO без world_t и tess"
status: completed
effort: m
tags: ["wld", "мир"]
phase: "m02-world-maps"
completed_at: 2026-12-16
---

## Задача
Перевести tr_dfw.cpp на прямую отрисовку GPU VBO/IBO кластеров .dfw с CPU clusterBvh без AppendClusterSlices, world_t, msurface_t и CPU-тесселяции tess (снимает лимит SHADER_MAX_VERTEXES)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/render/vulkan/tr_dfw.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/2 разбиения WLD-07 (рендер-мир; разблокирует WLD-05 и IBL-02).
- 16.12: Прямой рендеринг кластеров .dfw из device-local GPU SoA VBO + 32-bit IBO через clusterBvh без AppendClusterSlices, msurface_t, srfTriangles_t, mnode_t, R_BuildWorldVBO и vk_mikktspace; сохранён потоковый fallback для динамических шейдеров и все LOD-диапазоны для WLD-05; dfw_vbo_pack_test + 19/19 CI полос PASS (0 VUID).
