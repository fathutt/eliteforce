---
id: "VOL-07"
title: "Дождь на GPU: симуляция, зоны, ветер, weatherBrushes"
status: pending
effort: l
tags: ["vol", "погода"]
dependencies: ["VOL-08"]
phase: "4 Рендер"
---

## Задача
Дождь на GPU: симуляция, зоны, ветер, weatherBrushes
- **§:** 43.3
- **Блокер:** VOL-08
- **Источник:** находка 31
- **Пачка/находка:** somaz · находка 31 · ВЗЯТЬ, дождь нужен
- **Источник кода:** ПРОВЕРЕНО: xycaleth rend2-dev/weather (GPLv2) — 50k капель на transform feedback. Ветра, зон и рабочей карты глубины там НЕТ, берётся половина

## Заметки
- ЗАЯВКА: дождь есть минимум на двух ретейл-картах
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_WorldEffects.cpp:1160-1173 — покадровый CPU-цикл по каждой частице (`part->mVelocity += partForce; ... mOutside.PointOutside(part->mPosition, mWidth, mHeight)`); tr_WorldEffects.cpp:1025 `/* TODO: Non Global Wind Zones`. Ни одного compute-шейдера погоды нет — в code/rd-vulkan/shaders/glsl единственный .comp это normalmap.comp.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: CPU-цикл по частицам в tr_WorldEffects.cpp, зон ветра нет (TODO), compute погоды нет. Блокер VOL-08 — см. его переформулировку.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»): без BSP weatherBrushes — использовать top-down depth map / зоны из Blender вместе с VOL-32.
