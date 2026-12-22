---
id: "ENG-28"
title: "ENG-28"
status: completed
tags: ["eng"]
completed_at: 2026-12-22
---

## Задача

## Заметки
- 22.12: Art PBR brief P3-1 + P3-2: (1) P3-1 World-Space Macro Variation — добавлен ключ macro_variation (<strength> или (<strength>, <scale_meters>), по умолчанию 0.0 / 14.0 м) в dfm.h, dfm_load.cpp, tr_local.h, tr_shader.cpp, global.h, vk_shade_geometry.cpp, pbr.glsl (битово-точный 3D integer value noise MacroValueNoise3D без доп. текстур) и gen_frag.tmpl (модуляция diffuse ±12% и roughness ±0.10). (2) P3-2 Grazing IBL F90 — в CalcIBLContribution (common/pbr.glsl) добавлен f90 = clamp(50.0 * specular.g, 0.0, 1.0) для гашения голубой дымки на сверхматовых пористых orms:-диэлектриках (F0 < 0.02). dfm_test проверен red->green, ctest 155/155, гейт 6/6 (policy release tests smoke smokejo smokepbrchar) зелёный.
