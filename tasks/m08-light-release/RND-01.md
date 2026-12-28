---
id: "RND-01"
title: "Специализация Vulkan-рендерера Hazard Engine под Star Trek FPS"
status: pending
effort: xl
tags: ["rnd", "рендерер-(vulkan)"]
phase: "m08-light-release"
---

## Задача
Специализация Vulkan-рендерера Hazard Engine под Star Trek FPS: GPU-инстансинг dffx через RE_AddFxInstances + процедурный лучевой шейдер FxMode::EnergyBeam со скользящим dlight, динамический техно-свет палуб (LCARS/Red Alert/обесточка), локальные отражения (SSR / per-room parallax IBL), крупноплановый SSS кожи/роговицы/rim-light и 3D-режим сканирования трикодера
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «добиваем фундамент и рендерер. все пункты по развитию принимаю.»

## Заметки
- 28.12 (Phase 1): переведён Ef2DffxHost (cg_fx_host.cpp) на GPU-инстансинг RE_AddFxInstances (32 768 SSBO GpuFxInstance, снят потолок 900 refEntity_t для спрайтов/квадов/линий/молний), добавлен процедурный Vulkan-шейдер FxMode::EnergyBeam (RFX_MODE_ENERGY_BEAM = 4 в fx_particle.{vert,frag}: 2.2x ореол, HDR-ядро, плазменный импульс, опциональная электрическая дуга, мягкое сужение концов, premulAlpha для аддитивных GPU-частиц) и скользящий динамический свет вдоль луча (ComputeBeamSlideLight, лимит 8/кадр); переведён ET_BEAM (cg_main.cpp SubmitBeamQuad) с CPU polyVert_t на FxMode::EnergyBeam + beam dlight. Тесты fx_batch_test и cg_camera_test (red-to-green).
