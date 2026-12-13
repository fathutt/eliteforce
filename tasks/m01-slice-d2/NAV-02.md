---
id: "NAV-02"
title: "Завендорить Recast/Detour v1.6.0 и зафиксировать формат .dfnav"
status: pending
effort: s
tags: ["nav", "навигация"]
phase: "m01-slice-d2"
---

## Задача
Завендорить recastnavigation v1.6.0 (zlib) в third_party/ + CMake и зафиксировать общий с DF2 бинарный формат навмеша .dfnav (с запиской DF2)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** third_party/, CMakeLists.txt, src/asset/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/3 разбиения NAV-01 (в DF2 recastnavigation только завендорен, обвязки ещё нет).
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): без велосипедного чанк-контейнера — .dfnav делать максимально тонкой обёрткой (~80 LOC): 32-байтный заголовок (magic, version, dtNavMeshParams, numTiles, crc) + сырые байты dtMeshTile из родной сериализации Recast/Detour (как в Sample_TileMesh и KOTOR).
