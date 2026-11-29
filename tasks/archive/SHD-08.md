---
id: "SHD-08"
title: "Point shadows (cube, 9-точечный Poisson)"
status: completed
effort: l
tags: ["shd", "тени"]
---

## Задача
Point shadows (cube, 9-точечный Poisson)
- **§:** ф8
- **Блокер:** SHD-05
- **Источник:** роадмап §7

## Заметки
- Опционально
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Точечные тени куба реализованы: шесть граней в атласе 3x2, PCF на девять выборок. Отличие от заголовка одно - выборки берутся регулярной сеткой 3x3, а не по диску Пуассона. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/global.h:64-66 "#define SHADOW_TILE_COLS 3 / #define SHADOW_TILE_ROWS 2 / #define SHADOW_FACE_COUNT 6"; code/rd-vulkan/tr_backend.cpp:1611 "for ( face = 0; face < SHADOW_FACE_COUNT; face++ )" с R_SetupShadowMatrices на каждую грань; code/rd-vulkan/shaders/glsl/light_frag.tmpl:157 "// Nine, and the answer is how many of them agree." и :168-176 цикл 3x3 с усреднением сравнений (return sum * (1.0 / 9.0)), выборка через shadowFaceUV (:84).
