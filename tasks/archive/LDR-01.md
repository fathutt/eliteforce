---
id: "LDR-01"
title: "Проверки индексов в CMod_LoadLeafs, CMod_LoadLeafBrushes, CMod_LoadLeafSurfaces"
status: cancelled
effort: m
tags: ["ldr", "загрузчики"]
phase: "1 Фундамент"
cancelled_at: 2026-12-07
---

## Задача
Проверки индексов в CMod_LoadLeafs, CMod_LoadLeafBrushes, CMod_LoadLeafSurfaces (src/core/cm_load.cpp) + случай в полосе badbsp; остальные проверки сделаны
- **§:** 45.3
- **Источник:** находка 18
- **Пачка/находка:** Quake3e · находка 18 · взять
- **Источник кода:** НАЙТИ ИНСТРУМЕНТОМ, А НЕ ГЛАЗАМИ 08.09: проверки целостности BSP ищутся ФАЗЗИНГОМ, а не чтением кода: libFuzzer или AFL++ на загрузчик, корпус из наших карт. Так весь мир снаружи игр закаляет разборщики форматов — шрифты, PDF, картинки. Инструмент под Apache, но это инструмент, по LIC-01 можно
- **Эпик: разбор:** падения на кривых данных

## Заметки
- Крупнейшая невыполненная часть §45. Работа, не исследование
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. большая часть работы сделана — заголовок и таблица лампов проверяются отдельным модулем (плюс tests/bsp_header_test.cpp и лейн badbsp), а рендерный загрузчик tr_bsp.cpp проверяет диапазоны почти везде. Незакрытыми остались лист-лампы коллизии (leafs/leafbrushes/leafsurfaces). ДОКАЗАТЕЛЬСТВО: code/qcommon/cm_bsp_check.h:77 `const char *BSP_CheckHeader( const unsigned char *data, size_t len );`, вызывается в code/qcommon/cm_load.cpp:995; в загрузчиках появились проверки индексов — tr_bsp.cpp:2260 "R_LoadSurfaces: surface %i wants verts %i..%i of %i in %s", :2468 "node %i has plane %i of %i", :2601 "R_LoadMarksurfaces: surface %i of %i out of range", :3022 "R_LoadLightGridArray: cell %i names grid entry %u of %i", cm_load.cpp:238/315/505 то же для коллизии. Но cm_load.cpp:446-448 `for ( i=0 ; i<count ; i++, in++, out++) { *out = LittleLong (*in); }` — CMod_LoadLeafBrushes копирует индексы без единой проверки, так же CMod_LoadLeafSurfaces (:456) и CMod_LoadLeafs (:345), где cluster/area/firstLeafBrush берутся из файла как есть.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: «10 мест» устарело: СВЕРКА 27.08 — заголовок и таблица лампов проверяются (cm_bsp_check, tests/bsp_header_test.cpp, полоса badbsp), tr_bsp почти везде; без проверок остались CMod_LoadLeafs/LeafBrushes/LeafSurfaces. ПРАВКА: «Проверки индексов в CMod_LoadLeafs, CMod_LoadLeafBrushes, CMod_LoadLeafSurfaces (src/core/cm_load.cpp) + случай в полосе badbsp; остальные проверки сделаны».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Проверки целостности BSP: 10 мест»
- 30.11 (REG-CLEAN, P0): расширить на всю пачку A2611-15 в коллизии — cm_patch.cpp:895-998,352-375 (borderPlanes[26], cGrid_t), cm_load.cpp:219-698, cm_trace.cpp:236 (cmg.shaders на sub-BSP), cm_polylib.cpp:178.
- 07.12 (СЛОВО ВЛАДЕЛЬЦА 07.12, аудит костылей проход 2): латание загрузчика BSP cm_load.cpp/cm_patch.cpp не нужно — BSP и clipMap_t уходят под снос в WLD-07.
