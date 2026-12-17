---
id: "VOL-04"
title: "Валы Герстнера"
status: completed
effort: s
tags: ["vol", "вода"]
phase: "m06-fx-atmo"
completed_at: 2026-12-17
---

## Задача
Валы Герстнера
- **§:** 43.1
- **Источник:** решение
- **Источник кода:** ПРОВЕРЕНО: нет — и не нужно. Валы Герстнера опубликованы (GPU Gems 1, гл. 1), это формула на десять строк
- **Файл:** assets/shaders/glsl/liquid.tmpl; assets/shaders/glsl/liquid_frag.tmpl

## Заметки
- Только вместе с дроблением водных поверхностей
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/liquid.tmpl:10-16 `// No deform here either, and that is not an omission. ... Nearly every retail water material carries \`deformVertexes wave\`` — вершинный путь воды не смещает ничего сам; «Gerstner» в дереве не встречается ни разу. liquid.tmpl:56-58 `// Interpolating a normalised direction across a large quad ... and a pool is a big quad` — водная поверхность по-прежнему несколько крупных граней, дробления водных поверхностей на загрузке нет (R_SubdividePatchToGrid в tr_bsp.cpp:1327 работает только с патчами).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: вершинный путь воды ничего не смещает, «Gerstner» в дереве нет. Блокер VOL-06 — см. его переформулировку.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S — блокер VOL-06 закрыт (512c73cf, сабдив 64u готов); осталась аналитическая сумма 3-4 волн Герстнера + нормаль в liquid.tmpl (с фильтром abs(in_normal.z)>0.7 для водопадов).
- 17.12: added 4 directional Gerstner waves + analytical tangent/bitangent normal in liquid.tmpl (abs(normal.z)>0.7 waterfall filter, speed=0 deterministic freeze, normalScale=0 flat); mirrored in tr_liquid_waves.h and covered by liquid_waves_test.
