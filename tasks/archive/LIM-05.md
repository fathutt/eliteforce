---
id: "LIM-05"
title: "Кластеризованный свет"
status: completed
effort: l
tags: ["lim", "свет"]
---

## Задача
Кластеризованный свет
- **§:** 4
- **Блокер:** LIM-01
- **Источник:** решение
- **Источник кода:** ПРОВЕРЕНО 08.09: то же, что CLF-01 — Wicked Engine (MIT), тайловый forward

## Заметки
- Настоящий подъём — не константа
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_local.h:900-903 — "Nothing does that yet - the map is still filled and consumed inside one light's turn - but Clustered Forward+ is still in the plan, and it is what removes \"one light per pass\""; grep по clustered/froxel/tiled light/forward+ по всему code/ даёт только этот один комментарий.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «сделана по факту», уверенность средняя. ОСНОВАНИЕ: Кластеризованный свет сделан в CLF-01: маска источников на кластер в световом UBO, common/cluster.glsl, r_clusteredLights 1, tests/cluster_test.cpp и полоса smokecluster (файлы в дереве есть); сверка LIM-05 27.08 старше; остаток CLF-01 (декали) не про свет. Хеша коммита в строках нет. ПРАВКА: сделано: исполнено в CLF-01 (световая часть); ссылку на CLF-01 записать в заметку.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09, сквозной пункт: сделано под другим ID — CLF-01
