---
id: "WLD-08"
title: "Рендерить кластеры .dfw напрямую из GPU VBO/IBO без world_t и tess"
status: pending
effort: m
tags: ["wld", "мир"]
phase: "m02-world-maps"
---

## Задача
Перевести tr_dfw.cpp на прямую отрисовку GPU VBO/IBO кластеров .dfw с CPU clusterBvh без AppendClusterSlices, world_t, msurface_t и CPU-тесселяции tess (снимает лимит SHADER_MAX_VERTEXES)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/render/vulkan/tr_dfw.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/2 разбиения WLD-07 (рендер-мир; разблокирует WLD-05 и IBL-02).
