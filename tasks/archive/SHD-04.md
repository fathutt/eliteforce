---
id: "SHD-04"
title: "Качество: PCF, смещение вдоль нормали"
status: completed
effort: m
tags: ["shd", "тени"]
---

## Задача
Качество: PCF, смещение вдоль нормали
- **§:** тени
- **Блокер:** SHD-03
- **Источник:** решение

## Заметки
- Стадия 4
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Качество уже есть: PCF по девяти тапам с радиусом из r_shadowMapPCF и наклонно-зависимое normal offset из r_shadowMapNormalOffset. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/light_frag.tmpl:164-178 - PCF 3x3: "vec2 step_ = shadowParams2.y * invAtlas;" ... "sum += ( here > there ) ? 0.0 : 1.0;" ... "return sum * ( 1.0 / 9.0 );"; смещение вдоль нормали - light_vert.tmpl:85-90 "shadowDir = mat3(shadowRotation) * ( shadowNormal * (shadowParams2.x * shadowSlope) - L.xyz );"; cvar'ы r_shadowMapPCF/r_shadowMapNormalOffset заведены в tr_init.cpp:1121/1131.
