---
id: "SPR-02"
title: "Локальный ветер для инстансированных спрайтов"
status: cancelled
effort: m
tags: ["spr", "спрайты"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
Локальный ветер для инстансированных спрайтов: зоны ветра в шейдер surface_sprite_vert (GPU-путь), позиция спрайта — уже в инстансе
- **§:** 23
- **Источник:** заявка

## Заметки
- Строка на вызов, зоны уже есть
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_surfacesprites.cpp:196 `if (R_GetWindSpeed(targetspeed, NULL))` и :236 `if (R_GetWindVector(retwindvec, NULL))` — позиция по-прежнему не передаётся, хотя зоны есть: code/rd-vulkan/tr_WorldEffects.cpp:369 `bool R_GetWindVector(vec3_t windVector, vec3_t atpoint)`. На новом GPU-пути ветер тоже не локальный: code/rd-vulkan/vk_vbo_surfacesprites.cpp:251-252 `block.wind = ss->wind; block.windIdle = ss->windIdle;` — константы стадии, положенные в SSBO на загрузке.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: «Строка на вызов» верна только для запасного CPU-пути (tr_surfacesprites.cpp); на основном GPU-пути ветер — константы стадии в SSBO на загрузке (vk_vbo_surfacesprites.cpp:251), и локальный ветер там требует передать зоны ветра в шейдер. Размер S занижен. ПРАВКА: Новая формулировка: «Локальный ветер для инстансированных спрайтов: зоны ветра в шейдер surface_sprite_vert (GPU-путь), позиция спрайта — уже в инстансе»; размер M; файлы src/render/vulkan/vk_vbo_surfacesprites.cpp, assets/shaders/glsl/surface_sprite_vert.tmpl.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Передать спрайту его позицию для локального ветра»
- 08.12: снято (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»). Перекрыто MAP-01c (ветер и зоны для современной инстансированной листвы, не Q3 surfaceSprites).
