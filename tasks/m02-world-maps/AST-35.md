---
id: "AST-35"
title: "Загружать .ktx2 в Vulkan-рендере и снести stb_dxt после PIL-03"
status: pending
effort: m
tags: ["ast", "ассеты"]
phase: "m02-world-maps"
dependencies: ["AST-14"]
---

## Задача
Поддержать загрузку .ktx2 в Vulkan-рендере с приоритетом над .png и прямым upload BCn-блоков и мипов без rygCompress; снести stb_dxt.h после PIL-03
- **Блокер:** AST-14
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/render/vulkan/tr_image_load.cpp, src/render/vulkan/vk_image.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «8. берём встроенный MIT-кодер»): срез 2/3 разбиения AST-14.
