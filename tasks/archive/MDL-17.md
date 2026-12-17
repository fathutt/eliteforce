---
id: "MDL-17"
title: "Добавить поддержку морф-таргетов (blendshapes) в .dfo 2.0 и GPU-скиннинг"
status: completed
effort: m
tags: ["mdl", "модели"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
Реализовать чанк MRPH (зарезервированный FourCC в dfo_df3.h) для морф-таргетов/blendshapes: экспорт glTF primitives.targets в df3convert, компактный SSBO/буфер дельт позиций+нормалей в Vulkan vertex shader поверх GPU-скиннинга MDL-14, и треки весов в анимации/лицевом слое MDL-1 (корректирующие складки, микромимика FACS поверх 37 лицевых костей MDL-15).
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 16.12: «пока без морфтаргетов, но надо заложить возможность и создать отдельную задачу»
- **Файл:** src/asset/dfo_df3.{h,cpp}; tools/convert/model_compile.cpp; src/render/vulkan/tr_dfo.cpp; assets/shaders/glsl/gen_vert.tmpl
- **Источник кода:** ours

## Заметки
- 16.12: FourCC MRPH зарезервирован в dfo_df3.h и DF3-Humanoid-Skeleton.md; скелет MDL-15 (99 костей, из них 37 лицевых) спроектирован так, чтобы морф-таргеты (FACS/ARKit коррективы) ложились аддитивно на ту же геометрию Head без смены скелета и клипов MDL-16.
- 16.12: блокер MDL-15 закрыт — FourCC MRPH зарезервирован в dfo_df3.h, скелет df3_humanoid зафиксирован.
- 17.12: Реализован чанк MRPH v1 в .dfo 2.0 (src/asset/dfo_df3.{h,cpp}: разрежённые дельты dp/dn по вершинам, строгая валидация границ/сортировки/имён/NaN), экспорт glTF primitives.targets + targetNames + weights в tools/convert/model_compile.cpp с сохранением ремапа вершин через OptimizeMeshBuffers(), клиентские веса SetMorphWeight + автоподкачка корректирующих FACS-весов из FacialLayer (MDL-1) в dfo_runtime.{h,cpp}, и GPU-морфинг через std430 SSBO (Set 0 Binding 14, vkUniformBones_t.morphMeta) до скиннинга в assets/shaders/glsl/gen_vert.tmpl + CPU fallback в tr_dfo.cpp. Покрыто ctest dfo_morph_test.
