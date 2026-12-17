---
id: "AST-35"
title: "Загружать .ktx2 в Vulkan-рендере и снести stb_dxt после PIL-03"
status: completed
effort: m
tags: ["ast", "ассеты"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Поддержать загрузку .ktx2 в Vulkan-рендере с приоритетом над .png и прямым upload BCn-блоков и мипов без rygCompress; снести stb_dxt.h после PIL-03
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/render/vulkan/tr_image_load.cpp, src/render/vulkan/vk_image.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «8. берём встроенный MIT-кодер»): срез 2/3 разбиения AST-14.
- 17.12: Добавлена прямая загрузка 2D .ktx2 в Vulkan-рендере с приоритетом над .png (image_header.cpp, tr_image_load.cpp, tr_image_pipe.cpp, vk_image.cpp: BC4/BC5/BC6H/BC7/RGBA8/RGBA16F + мипы + r_picmip + hot-reload, ComputeSliceBytes без rygCompress); удалён stb_dxt.h и рантаймовое сжатие BC3; покрыто image_header_test (RED->GREEN).
