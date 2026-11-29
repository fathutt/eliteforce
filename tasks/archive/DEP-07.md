---
id: "DEP-07"
title: "Шаг CI на свежем CMake"
status: completed
effort: s
tags: ["dep", "зависимости"]
---

## Задача
Шаг CI на свежем CMake
- **Источник:** Upgrades.md §6

## Заметки
- СДЕЛАНО 25.08: стадия cmake4 ставит CMake из pip и конфигурирует дерево и tools/winsymbol. Нашла сразу: у winsymbol нет вызова project() вообще.
