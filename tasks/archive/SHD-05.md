---
id: "SHD-05"
title: "Всенаправленные источники"
status: completed
effort: m
tags: ["shd", "тени"]
---

## Задача
Всенаправленные источники: куб
- **§:** тени
- **Блокер:** SHD-04
- **Источник:** решение

## Заметки
- Стадия 5, на машинерии префильтра
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Всенаправленный источник закрыт, но не кубмапой на машинерии префильтра, а атласом 3x2 из шести тайлов в одной 2D-картинке (vk_local.h:897-901 объясняет выбор: тайлы позволят потом класть несколько источников рядом). ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_backend.cpp:1513 "SIX faces and not one, which is the whole of SHD-05."; цикл tr_backend.cpp:1618 "for ( face = 0; face < SHADOW_FACE_COUNT; face++ )"; атлас 3x2 в code/rd-vulkan/shaders/glsl/global.h:64-66 "#define SHADOW_TILE_COLS 3 / SHADOW_TILE_ROWS 2 / SHADOW_FACE_COUNT 6"; выбор грани в шейдере - light_frag.tmpl:84 "int shadowFaceUV( vec3 d, out vec2 uv, out float axisDist )".
