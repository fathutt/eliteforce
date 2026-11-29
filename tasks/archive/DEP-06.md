---
id: "DEP-06"
title: "Vulkan-Headers 1.4.309 -> версия volk + static_assert"
status: completed
effort: s
tags: ["dep", "зависимости"]
---

## Задача
Vulkan-Headers 1.4.309 -> версия volk + static_assert
- **Источник:** Upgrades.md §4

## Заметки
- СДЕЛАНО 25.08: пин 1.4.359, то есть версия volk, а не «самая свежая». Расхождение односторонне безопасно, и это теперь static_assert над включением volk, а не память. Мутирован. Лицензия оказалась лучше записанного: SPDX Apache-2.0 OR MIT, MIT совместим напрямую - исключение LLVM больше не то, на чём держится аргумент.
