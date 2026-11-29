---
id: "VOL-04"
title: "Валы Герстнера"
status: pending
effort: m
tags: ["vol", "вода"]
dependencies: ["VOL-06"]
phase: "4 Рендер"
---

## Задача
Валы Герстнера
- **§:** 43.1
- **Блокер:** VOL-06
- **Источник:** решение
- **Источник кода:** ПРОВЕРЕНО: нет — и не нужно. Валы Герстнера опубликованы (GPU Gems 1, гл. 1), это формула на десять строк

## Заметки
- Только вместе с дроблением водных поверхностей
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/liquid.tmpl:10-16 `// No deform here either, and that is not an omission. ... Nearly every retail water material carries \`deformVertexes wave\`` — вершинный путь воды не смещает ничего сам; «Gerstner» в дереве не встречается ни разу. liquid.tmpl:56-58 `// Interpolating a normalised direction across a large quad ... and a pool is a big quad` — водная поверхность по-прежнему несколько крупных граней, дробления водных поверхностей на загрузке нет (R_SubdividePatchToGrid в tr_bsp.cpp:1327 работает только с патчами).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: вершинный путь воды ничего не смещает, «Gerstner» в дереве нет. Блокер VOL-06 — см. его переформулировку.
