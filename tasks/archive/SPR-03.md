---
id: "SPR-03"
title: "GPU-инстансинг с генерацией из поверхности"
status: completed
effort: l
tags: ["spr", "спрайты"]
---

## Задача
GPU-инстансинг с генерацией из поверхности
- **§:** 23.3
- **Источник:** решение

## Заметки
- Образец организации — погода somaz (23.2)
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. GPU-инстансинг с генерацией из поверхности написан и включён по умолчанию: свой пайплайн-лейаут (`vk.pipeline_layout_surface_sprite`), свои шейдеры surface_sprite_vert/frag.tmpl, инстансы строятся на загрузке мира. Старый CPU-путь остался запасным (vk_shade_geometry.cpp:3866 «surfacesprites currently don't work with vbo enabled»). ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_vbo_surfacesprites.cpp:721 `void R_BuildSurfaceSpritesVBO( const world_t &worldData, int index )` — 835 строк: оценка числа спрайтов по треугольникам поверхности, генерация инстансов, SSBO и группы команд. code/rd-vulkan/tr_world.cpp:370-382 `if ( vk.vboWorldActive && r_surfaceSprites->integer )` ... `vk_push_surface_sprites_cmd( &group, sprite_stage->firstInstance, sprite_stage->instanceCount );` code/rd-vulkan/shaders/glsl/surface_sprite_vert.tmpl:114 `int idx = gl_VertexIndex & 3;` — квад раскрывается в вершинном шейдере; code/rd-vulkan/tr_local.h:52 `#define USE_VBO_SS` безусловно, tr_init.cpp:1304 `r_surfaceSprites`, "1".
