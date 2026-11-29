---
id: "DEP-01"
title: "Прогон стенда с -DUseInternalLibs=ON"
status: completed
effort: s
tags: ["dep", "зависимости"]
---

## Задача
Прогон стенда с -DUseInternalLibs=ON
- **Источник:** Upgrades.md §1

## Заметки
- СДЕЛАНО 25.08. Стадии internallibs (сборка с -DUseInternalLibs=ON) и internalpak (снимок pk3 этим бинарником). До них третьпартийные zlib/libpng/jpeg не компилировались ничем, что мы запускаем, а Windows-сборка состоит именно из них.
