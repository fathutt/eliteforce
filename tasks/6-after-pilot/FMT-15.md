---
id: "FMT-15"
title: "Очистить .dfw от Q3-артефактов (ENTS, SURF_*, overBright) и снять MAX_QPATH=64"
status: pending
effort: m
tags: ["fmt"]
phase: "3 Данные"
---

## Задача
Очистить .dfw от Q3-артефактов (ENTS, SURF_*, overBright) и снять MAX_QPATH=64
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/asset/dfw.h, tools/migrate/, tools/bake/df3_adapter.cpp, src/core/q_shared.h
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#2, #3). Заменить текстовый ENTS lump, сырые биты SURF_*/CONTENTS_* и *N submodels на типизированные чанки; перенести Q3-эвристики света (q3map_sun*0.025, _color 0..255, r_overBrightBits) из бейкера/рендера в df3migrate; канонизировать пути (singular, точные расширения) и снять лимит MAX_QPATH=64 (тихая обрезка в cm_dfw.cpp:471).
