---
id: "FMT-19"
title: "Перенести Q3-эвристики света из бейкера в df3migrate (LITS) и снять overBright в tr_dfw"
status: completed
effort: s
tags: ["fmt", "данные"]
phase: "m02-world-maps"
completed_at: 2026-12-16
---

## Задача
Перенести Q3-эвристики света (q3map_sun*0.025, _color 0..255, текстовый парсинг ламп) из tools/bake/df3_adapter.cpp в df3migrate с записью типизированного чанка LITS (dfw::Light) и убрать сдвиг overBright в tr_dfw.cpp (legacy tr_bsp overBright уходит в AMG-06)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)
- **Файл:** tools/bake/df3_adapter.cpp; tools/migrate/; src/render/vulkan/tr_dfw.cpp
- **Источник кода:** ours

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): выделено из FMT-15 (сплит: FMT-15 M схема .dfw + FMT-19 S свет бейкера + FMT-20 M MAX_QPATH), блокирует AMG-05.
- 16.12: moved Q3 light heuristics (q3map_sun*0.025, _color 0..255, textual classname light parsing, fake-sky suppression) from tools/bake/df3_adapter.cpp to tools/migrate/bsp_level.{h,cpp} emitting typed LITS (dfw::Light); removed overBright shift from tr_dfw.cpp and tr_dfw_vbo_pack.h; updated make_test_dfw.py and smokegridhot/smokeminlight checks.
