---
id: "NAV-02"
title: "Завендорить Recast/Detour v1.6.0 и зафиксировать формат .dfnav"
status: completed
effort: s
tags: ["nav", "навигация"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Завендорить recastnavigation v1.6.0 (zlib) в third_party/ + CMake и зафиксировать общий с DF2 бинарный формат навмеша .dfnav (с запиской DF2)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** third_party/, CMakeLists.txt, src/asset/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/3 разбиения NAV-01 (в DF2 recastnavigation только завендорен, обвязки ещё нет).
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): без велосипедного чанк-контейнера — .dfnav делать максимально тонкой обёрткой (~80 LOC): 32-байтный заголовок (magic, version, dtNavMeshParams, numTiles, crc) + сырые байты dtMeshTile из родной сериализации Recast/Detour (как в Sample_TileMesh и KOTOR).
- 13.12: завендорен recastnavigation v1.6.0 (6dc1667f, zlib) в third_party/recastnavigation/ (таргеты detour и recast), добавлен беззависимый тонкий бинарный кодек src/asset/dfnav.{h,cpp} (44-байтный заголовок magic/version/dtNavMeshParams/numTiles/crc32 + сырые dtMeshTile) и тест dfnav_test (16/16 ASan/UBSan, мутация CRC rc=1); обновлена записка DF2 temp/df2/from-df3-13-12.md; commit 9c4d9a0d.

## Итог
- Завендорен `recastnavigation` v1.6.0 (`6dc1667f`, zlib) в `third_party/recastnavigation/` (`detour` + `recast`), добавлен беззависимый тонкий бинарный кодек `src/asset/dfnav.{h,cpp}` и ASan/UBSan тест `dfnav_test` (`16/16`, мутация CRC `rc=1`).
- Записка DF2 дополнена в `temp/df2/from-df3-13-12.md`. Коммит: `9c4d9a0d`.
