---
id: "PBR-59"
title: "GPU-кластерный свет (SSBO + compute), снять MAX_DLIGHTS=32 и USE_PMLIGHT"
status: pending
effort: l
tags: ["pbr"]
phase: "4 Рендер"
---

## Задача
GPU-кластерный свет (SSBO + compute), снять MAX_DLIGHTS=32 и USE_PMLIGHT
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/render/vulkan/{tr_backend,tr_cluster,vk_shade_geometry}.cpp, src/render/common/tr_types.h
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): кластерная маска uint32 считается на CPU (~2 мс) в 16 KiB UBO с потолком Q3 MAX_DLIGHTS=32, vk_update_light_constants зовётся дважды через s_clusterMaskCache, жива старая ветка USE_PMLIGHT. Перевести кластеризацию на GPU compute + SSBO и снести USE_PMLIGHT.
