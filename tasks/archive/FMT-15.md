---
id: "FMT-15"
title: "Очистить схему .dfw от Q3-артефактов (типизированный ENTS, флаги, пути, без *N)"
status: completed
effort: m
tags: ["fmt"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Перевести чанк ENTS в .dfw на типизированные поля (включая нормализацию G_Spawn алиасов из g_spawn.cpp:224-290), убрать *N сабмодели, заменить сырые Q3 SURF_*/CONTENTS_* на флаги DF3 и канонические пути (dfw.{h,cpp}, cm_dfw.cpp, tr_dfw.cpp, g_spawn.cpp, tools/{migrate,convert})
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/asset/dfw.h; src/asset/dfw.cpp; src/game/common/sim/cm_dfw.cpp; src/game/common/sim/g_spawn.cpp; src/render/vulkan/tr_dfw.cpp; tools/convert/
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#2, #3). Заменить текстовый ENTS lump, сырые биты SURF_*/CONTENTS_* и *N submodels на типизированные чанки; перенести Q3-эвристики света (q3map_sun*0.025, _color 0..255, r_overBrightBits) из бейкера/рендера в df3migrate; канонизировать пути (singular, точные расширения) и снять лимит MAX_QPATH=64 (тихая обрезка в cm_dfw.cpp:471).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): разбито на 3 задачи — FMT-15 (M, схема .dfw + G_Spawn алиасы из ARC-92), FMT-19 (S, свет бейкера/overBright), FMT-20 (M, MAX_QPATH=64 отвязан от AMG-05).
- 17.12: Схема .dfw переведена на v2 (src/asset/dfw.{h,cpp}): типизированный бинарный чанк ENTS (Entity/EntityProp с типами String/Int/Float/Vec3/Vec4/Bool), явное поле submodelIdx вместо '*N' (SV_SetBrushModel принимает 'submodel:<N>'), нормализация 26 устаревших алиасов G_Spawn и удаление Radiant-ключей при импорте (удалены из fields[] в g_spawn.cpp), явные флаги DF3 kSurf*/kContent* с громким отказом на неизвестные биты в v2, канонизация путей (singular, lowercase, '/') в MATS/SKY_/FOGS/INST и автоматический in-memory апгрейд v1->v2 при загрузке существующих 46 карт. Обновлены cm_dfw.cpp, cm_load.cpp, sv_game.cpp, g_spawn.cpp, g_fx.cpp, tr_dfw.cpp, vk_image.cpp, tools/{convert,migrate}, покрыто tests/dfw_test.cpp (RED->GREEN, 107/107 ctest).
