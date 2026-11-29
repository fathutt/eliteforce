---
id: "VOL-19"
title: "Световые стили в объёме запекаются на загрузке"
status: pending
effort: m
tags: ["vol", "туман"]
phase: "4 Рендер"
---

## Задача
Световые стили в объёме запекаются на загрузке
- **§:** 24.1
- **Блокер:** VOL-09
- **Источник:** 20.08
- **Источник кода:** ПРОВЕРЕНО: нет. Наша работа

## Заметки
- Мигающая лампа не мигает в тумане; нужен пересчёт затронутых ячеек
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_bsp.cpp:2873-2878 «Light styles are baked as they stand at load. JKA drives them at runtime - flickering lamps, consoles, a strobe in a hangar - so fog under a styled light will not flicker with it. ... the fix is a pass that touches only the cells whose style changed». R_CreateLightGridImage вызывается один раз на загрузке карты и складывает стили в статичную 3D-текстуру (tr_bsp.cpp:2917-2957).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Сверка 27.08: tr_bsp.cpp прямо пишет, что стили в объёме запекаются на загрузке и мигающая лампа в тумане не мигает; блокер VOL-09 закрыт.
