---
id: "FND-76"
title: "Конвейеры живут между картами, таблица только растёт"
status: completed
effort: xs
tags: ["fnd", "vulkan"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Конвейеры живут между картами, таблица только растёт: на MAX_VK_PIPELINES каждая загрузка карты - ERR_DROP до vid_restart
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_frame.cpp:1595-1610; vk_pipelines.cpp:2375
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-07; рабочий ключ V07). Тяжесть: отказ загрузки (подозрение). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): сжато до XS (сбрасывать world-конвейеры в vk_release_resources_ex при >75% MAX_VK_PIPELINES=2304).
- 17.12: Flushed cached world pipelines across map loads once vk.pipelines_count reaches 75% of MAX_VK_PIPELINES via ShouldFlushWorldPipelines + vk_pipeline_key_test.
