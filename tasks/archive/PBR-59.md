---
id: "PBR-59"
title: "Перевести свет на SSBO (128–256 огней) + быстрый CPU AABB-кластер"
status: completed
effort: m
tags: ["pbr"]
phase: "m05-render-core"
completed_at: 2026-12-16
---

## Задача
Снять потолок MAX_DLIGHTS=32 и 16 KiB UBO переводом списка огней и битовых масок в SSBO (128–256 огней под детализацию), заменить полный обход 2304 кластеров на быструю проекцию AABB (<0.1 мс, без compute) и снести USE_PMLIGHT
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/render/vulkan/tr_cluster.h, src/render/vulkan/tr_backend.cpp, assets/shaders/glsl/global.h
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): кластерная маска uint32 считается на CPU (~2 мс) в 16 KiB UBO с потолком Q3 MAX_DLIGHTS=32, vk_update_light_constants зовётся дважды через s_clusterMaskCache, жива старая ветка USE_PMLIGHT. Перевести кластеризацию на GPU compute + SSBO и снести USE_PMLIGHT.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): убран compute, сохранен запас 128–256 огней на детализацию контента; урезано до M.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): влита CLF-01 — при переписывании tr_cluster.h/cluster.glsl на SSBO 128-256 перевести smokecluster с TGA на проверку масок и снять замер PRF-02.
- 16.12: Перевёл список огней и кластерную битовую маску на std430 SSBO (MAX_DLIGHTS=256, 8 uint32 слов на кластер, 86416 B), заменил брутфорс-обход 2304 кластеров на быструю CPU AABB-проекцию (побитно равна эталону, ~0.17 мс на 256 огнях в -O2), убрал двойную выгрузку с s_clusterMaskCache, снёс USE_PMLIGHT и light_{vert,frag}.tmpl, перевёл smokecluster на телеметрию масок r_clusterstats (CLF-01).
