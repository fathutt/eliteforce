---
id: "FND-73"
title: "vkAcquireNextImageKHR с VK_TIMEOUT/VK_NOT_READY считается успехом - сабмит ждёт"
status: completed
effort: s
tags: ["fnd", "vulkan"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
vkAcquireNextImageKHR с VK_TIMEOUT/VK_NOT_READY считается успехом - сабмит ждёт семафор, который никто не взведёт, показывается чужое изображение
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_frame.cpp:1257-1270
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-04; рабочий ключ V04). Тяжесть: неверное поведение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 03.12: классификация vkAcquireNextImageKHR (vk_classify_acquire_result): VK_TIMEOUT/VK_NOT_READY не ставят swapchain_image_acquired, гарды на initial swapchain transition и gamma pass, VK_SUBOPTIMAL_KHR -> swapchain_suboptimal, громкий отказ при swapchain_image_count > MAX_SWAPCHAIN_IMAGES; тест vk_device_pick_test; commit 62800081
