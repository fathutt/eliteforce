---
id: "FMT-15"
title: "Очистить схему .dfw от Q3-артефактов (типизированный ENTS, флаги, пути, без *N)"
status: pending
effort: m
tags: ["fmt"]
phase: "m02-world-maps"
---

## Задача
Перевести чанк ENTS в .dfw на типизированные поля (включая нормализацию G_Spawn алиасов из g_spawn.cpp:224-290), убрать *N сабмодели, заменить сырые Q3 SURF_*/CONTENTS_* на флаги DF3 и канонические пути (dfw.{h,cpp}, cm_dfw.cpp, tr_dfw.cpp, g_spawn.cpp, tools/{migrate,convert})
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/asset/dfw.h; src/asset/dfw.cpp; src/game/common/sim/cm_dfw.cpp; src/game/common/sim/g_spawn.cpp; src/render/vulkan/tr_dfw.cpp; tools/convert/
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#2, #3). Заменить текстовый ENTS lump, сырые биты SURF_*/CONTENTS_* и *N submodels на типизированные чанки; перенести Q3-эвристики света (q3map_sun*0.025, _color 0..255, r_overBrightBits) из бейкера/рендера в df3migrate; канонизировать пути (singular, точные расширения) и снять лимит MAX_QPATH=64 (тихая обрезка в cm_dfw.cpp:471).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): разбито на 3 задачи — FMT-15 (M, схема .dfw + G_Spawn алиасы из ARC-92), FMT-19 (S, свет бейкера/overBright), FMT-20 (M, MAX_QPATH=64 отвязан от AMG-05).
