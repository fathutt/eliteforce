---
id: "CLF-01"
title: "▲ Clustered Forward+: свет и декали в кластерах"
status: cancelled
effort: s
tags: ["clf", "свет"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
▲ Clustered Forward+: свет и декали в кластерах
- **§:** ф8
- **Источник:** роадмап §1
- **Файл:** src/render/vulkan/tr_cluster.h, assets/shaders/glsl/common/cluster.glsl, src/render/vulkan/tr_backend.cpp, tests/cluster_test.cpp
- **Источник кода:** ПРОВЕРЕНО 08.09: Wicked Engine (MIT), RenderPath3D_TiledForward.cpp — ПЛИТОЧНЫЙ forward подтверждён; кластерного в документации нет. Приёмы соседние, разница в разбиении по глубине

## Заметки
- JKA - лес alpha-blended поверхностей, deferred противопоказан. Заготовка: CalcDynamicLightContribution в pbr.glsl
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/common/pbr.glsl:121 "vec3 CalcDynamicLightContribution(" и :135 "for ( int i = 0; i < u_lights.num_lights; i++ )" - плоский перебор всех источников на фрагмент, вызывается из gen_frag.tmpl:529; никакой кластеризации света в дереве нет (все попадания по "cluster" в rd-vulkan - это PVS-кластеры BSP, tr_bsp.cpp:862-908).
- 31.08: СДЕЛАНА НАПОЛОВИНУ - свет. Сетка 16x9x16 кластеров как арифметика в code/rd-vulkan/tr_cluster.h с тестом tests/cluster_test.cpp (39577 проверок); назначение "какой источник достаёт до какой коробки" считается раз в кадр в vk_update_light_constants и уезжает на карту как одно слово uint32 на кластер (маска, не список: MAX_DLIGHTS равно 32 и поднять его нельзя, tr_types.h). Маска живёт в уже привязанном световом UBO последним полем, упакована в uvec4 (std140 паддит массив uint до 16 байт на элемент). Глубина сетки 16 срезов, а не 24, потому что maxUniformBufferRange гарантирован только 16384 байта, а vkUniformLight_t уже был 3456 - static_assert в vk_local.h. Фрагмент: common/cluster.glsl, один тест бита перед циклом. Cvar r_clusteredLights, по умолчанию 1. Полоса smokecluster: три кадра, сравнение без допуска, третий кадр с выключенной лампой как контроль. НЕ СДЕЛАНО: декали (MIG-02), и замера выигрыша нет - см. PRF-02.
- 08.09 ПЕРЕОЦЕНКА — ПОВЫСИТЬ: По той же причине, что MIG-02.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Свет в кластерах сделан (заметка: маска на кластер, r_clusteredLights 1, smokecluster); остаток — декали, у которых есть своя строка MIG-02, и замер выигрыша (профиль PRF-02 закрыт и доступен); полоса smokecluster утверждает сравнением кадров без допуска — BENCH-PIC-01; ФАЙЛ со старыми путями. ПРАВКА: частично: «Остаток: замер выигрыша кластеров профилем PRF-02; декали — в MIG-02; полосу smokecluster перевести с кадров на утверждение о масках кластеров»; ФАЙЛ → src/render/vulkan/tr_cluster.h, assets/shaders/glsl/common/cluster.glsl, src/render/vulkan/tr_backend.cpp, tests/cluster_test.cpp.
- ФАЙЛ 24.09 по ревью 23.09: было «code/rd-vulkan/tr_cluster.h, code/rd-vulkan/shaders/glsl/common/cluster.glsl, code/rd-vulkan/tr_backend.cpp, tests/cluster_test.cpp»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): свет сделан 31.08, декали сняты в MIG-02, UBO-кластер сносится в PBR-59; остаток (smokecluster + замер PRF-02) перенесён в PBR-59.
