---
id: "ENG-26"
title: "ENG-26"
status: completed
tags: ["eng"]
completed_at: 2026-12-21
---

## Задача

## Заметки
- 21.12: Профилирование gym выявило: (1) ShaderRequiresCPUDeforms() безусловно возвращал qtrue даже при numDeforms==0, полностью отключая GPU VBO/скиннинг для всех .dfo (591k вершин/проход, 50.7ms CPU drawsurfs с AO prepass / 19.6ms без него); починено + VBO_Flush в RB_SurfaceDfo только для world VBO (разблокирован sameVboBatch). (2) В vk_bloom.cpp motion blur и godrays передавали world.modelMatrix (единичную) вместо world.modelViewMatrix, из-за чего godrays маршировали к (0,0,0) и давали полосу/шов по небу. (3) В skycube.frag сглажен край диска солнца (хорда length(dir-sunDir), квадратичный спад + innerGlow). (4) Добавлен vk_resume_main_render_pass() с VKZ_MAIN после RB_ShadowMapFill, чтобы gpu/main не утекал в gpu/post. Гейт 6/6 (policy release tests smoke smokejo smokeshadowmap), 0 Vulkan validation errors.
