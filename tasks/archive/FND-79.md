---
id: "FND-79"
title: "Индекс изображения свопчейна не ограничен MAX_SWAPCHAIN_IMAGES (8)"
status: completed
effort: xs
tags: ["fnd", "vulkan"]
phase: "1 Фундамент"
completed_at: 2026-12-08
---

## Задача
Индекс изображения свопчейна не ограничен MAX_SWAPCHAIN_IMAGES (8)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_swapchain.cpp:221,258; vk_frame.cpp:1382,1800
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-10; рабочий ключ V10). Тяжесть: выход за границы (подозрение). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): уже починено в FND-73 (62800081) — vk_swapchain.cpp:277-281 и vk_classify_acquire_result() громко режут > MAX_SWAPCHAIN_IMAGES.
