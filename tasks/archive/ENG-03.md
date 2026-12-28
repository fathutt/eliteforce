---
id: "ENG-03"
title: "Синк визуальных обновлений DF3 ENG-55..56"
status: completed
effort: m
tags: ["eng", "движок-/-рендер"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Синк визуальных обновлений DF3 ENG-55..56 (3D .cube LUT цветокоррекция, зональный post_process_volume, ретро-пикселизация 3D VFX по профилю dffx, сохранение ART-01 политики сэмплеров)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «у df3 подъехали еще визуальные обновления, забираем сразу себе»

## Заметки
- 28.12: перенесены DF3 ENG-55..56 (e2142d01, GPLv2-only, без saber-путей): 3D .cube LUT цветокоррекция и зональный post_process_volume (vk_lut.h, tonemap.frag, bloom_blend.frag, vk_bloom.cpp, cl_hotreload) + ретро-пикселизация 3D VFX по профилю dffx (r_retroEffects, fx_particle.frag, vk_sampler_policy.h с сохранением ART-01); 154/154 ctest + CI + живая Vulkan-валидация (0 VUID, 0 leaks), commit bdd3e3a5
