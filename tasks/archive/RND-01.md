---
id: "RND-01"
title: "Специализация Vulkan-рендерера Hazard Engine под Star Trek FPS"
status: completed
effort: xl
tags: ["rnd", "рендерер-(vulkan)"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Специализация Vulkan-рендерера Hazard Engine под Star Trek FPS: GPU-инстансинг dffx через RE_AddFxInstances + процедурный лучевой шейдер FxMode::EnergyBeam со скользящим dlight, динамический техно-свет палуб (LCARS/Red Alert/обесточка), локальные отражения (SSR / per-room parallax IBL), крупноплановый SSS кожи/роговицы/rim-light и 3D-режим сканирования трикодера
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «добиваем фундамент и рендерер. все пункты по развитию принимаю.»

## Заметки
- 28.12 (Phase 1): переведён Ef2DffxHost (cg_fx_host.cpp) на GPU-инстансинг RE_AddFxInstances (32 768 SSBO GpuFxInstance, снят потолок 900 refEntity_t для спрайтов/квадов/линий/молний), добавлен процедурный Vulkan-шейдер FxMode::EnergyBeam (RFX_MODE_ENERGY_BEAM = 4 в fx_particle.{vert,frag}: 2.2x ореол, HDR-ядро, плазменный импульс, опциональная электрическая дуга, мягкое сужение концов, premulAlpha для аддитивных GPU-частиц) и скользящий динамический свет вдоль луча (ComputeBeamSlideLight, лимит 8/кадр); переведён ET_BEAM (cg_main.cpp SubmitBeamQuad) с CPU polyVert_t на FxMode::EnergyBeam + beam dlight. Тесты fx_batch_test и cg_camera_test (red-to-green).
- 29.12: Phase 2 завершена (per-room parallax IBL, динамический свет палуб Normal/Yellow/Red Alert/Blackout + авто-сбор консольных LCARS bounce lights, dual-lobe skin SSS на static+GPU dlights + wet cornea catchlight, 3D Tricorder tactical scan sonar wave + role-colored DF3_OVERLAY_TECH); red-to-green tr_pbr_specialty_test, 158/158 ctest, live Vulkan r_validation=1 (0 VUID, 0 leaks) на ent-deck1_bridge и s01e05_borg_cube.
