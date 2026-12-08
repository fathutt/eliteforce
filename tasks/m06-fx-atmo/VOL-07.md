---
id: "VOL-07"
title: "Рендерить дождь/снег через Vulkan instancing (4k–8k) + depth крыш"
status: pending
effort: m
tags: ["vol", "погода"]
dependencies: ["FX-17"]
phase: "m06-fx-atmo"
---

## Задача
Заменить CPU-осадки tr_WorldEffects.cpp на 1-draw Vulkan instancing (FX-17, 4k–8k частиц) со статической top-down depth-картой крыш и зонами ветра (без OpenGL transform-feedback и weatherBrushes; закрывает погодную часть VOL-32)
- **§:** 43.3
- **Блокер:** FX-17
- **Источник:** находка 31
- **Пачка/находка:** somaz · находка 31 · ВЗЯТЬ, дождь нужен
- **Источник кода:** ПРОВЕРЕНО: xycaleth rend2-dev/weather (GPLv2) — 50k капель на transform feedback. Ветра, зон и рабочей карты глубины там НЕТ, берётся половина
- **Файл:** src/render/vulkan/tr_WorldEffects.cpp, tools/convert/

## Заметки
- ЗАЯВКА: дождь есть минимум на двух ретейл-картах
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_WorldEffects.cpp:1160-1173 — покадровый CPU-цикл по каждой частице (`part->mVelocity += partForce; ... mOutside.PointOutside(part->mPosition, mWidth, mHeight)`); tr_WorldEffects.cpp:1025 `/* TODO: Non Global Wind Zones`. Ни одного compute-шейдера погоды нет — в code/rd-vulkan/shaders/glsl единственный .comp это normalmap.comp.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: CPU-цикл по частицам в tr_WorldEffects.cpp, зон ветра нет (TODO), compute погоды нет. Блокер VOL-08 — см. его переформулировку.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»): без BSP weatherBrushes — использовать top-down depth map / зоны из Blender вместе с VOL-32.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): убран OpenGL transform-feedback и weatherBrushes; урезано до M.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): влита VOL-08 — критерий приёмки VOL-07 включает тест «0 частиц под крышей» по новой top-down depth-карте (без ретейл BSP outside-cache).
