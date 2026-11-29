---
id: "GEO-04"
title: "MAX_GRID_SIZE 65 -> 129"
status: cancelled
effort: s
tags: ["geo", "геометрия"]
---

## Задача
MAX_GRID_SIZE 65 -> 129
- **§:** 44.3
- **Блокер:** измерить
- **Источник:** находка 26
- **Пачка/находка:** Quake3e · находка 26 · отложить, сначала измерить
- **Источник кода:** ДУБЛЬ LIM-09 08.09, и обе поглощены FMT-04

## Заметки
- У них качели; но как ПРОВЕРКА размера патча нужна независимо
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. вторая половина заметки закрыта — независимая проверка размера патча (R_ReportPatches: число SF_GRID-поверхностей и вершин) написана и печатается при загрузке карты. Сама константа 65 -> 129 не тронута. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_local.h:1131 `#define MAX_GRID_SIZE 65 // max dimensions of a grid mesh in memory` — не поднят (в коллизии code/qcommon/cm_patch.h:89 `#define CM_MAX_GRID_SIZE 129` было 129 и до этого). Замер есть: code/rd-vulkan/tr_bsp.cpp:3977 `Com_Printf( "world patches: %i surface(s), %i vertex(es) at r_subdivisions %g\n", ... )`, с комментарием :3939 "THIS IS THE NUMBER r_subdivisions CONTROLS, and until it was printed there was no way to see the setting do anything".
