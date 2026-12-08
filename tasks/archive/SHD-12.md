---
id: "SHD-12"
title: "Тень персонажа от направления из светосетки"
status: cancelled
effort: l
tags: ["shd", "тени"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
Тень персонажа от направления из светосетки
- **Источник:** решение 21.08
- **Источник кода:** ПРОВЕРЕНО: ioquake3 code/renderergl2 (GPLv2), проверено 08.09 — pshadow_fp/vp.glsl — проекционные тени; направление из светосетки наше

## Заметки
- Это то, что действительно заменяет блоб ВЕЗДЕ. R_SetupEntityLightingGrid уже считает для каждой энтити ambient, directed и направление; нужна ортографическая карта вдоль него, то есть машинерия SHD-07 (CSM), а не перспективный куб SHD-05

Перенесено 25.08 из docs/backlog/tasks.tsv, который был вторым реестром и удалён; там эта строка была SHD-12.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_shadows.cpp:57-58 "cg_shadows 1 - the blob mark on the ground - is still here and is still the default. ... What replaces it everywhere is a shadow aimed by the light grid, which is SHD-12 and is not written yet."; code/rd-vulkan/tr_light.cpp:216 "VectorNormalize2( direction, ent->lightDir );" - направление из светосетки по-прежнему считается и никем для тени не используется; grep "cascade" по code/ не даёт ни одного совпадения (CSM/SHD-07 нет).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Предмет жив (tr_shadows.cpp: «SHD-12… is not written yet»; ent->lightDir для тени никем не используется), но блокер SHD-07 фактически закрыт: ортографическая машинерия каскадов есть в PBR-43 (tr_sun_shadow.h). ПРАВКА: открыто, блокер снять: «Тень персонажа ортографической картой вдоль направления светосетки (ent->lightDir) на машинерии каскадов солнца PBR-43; заменяет блоб cg_shadows 1 (SHD-06)».
- БЛОКЕР 24.09: было «SHD-07», стало «-» — ревью 23.09
- 08.12: снято (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»). Тень персонажа от Q3 lightgrid — архаика; разблокирована SHD-06 (снос tr_shadows.cpp).
