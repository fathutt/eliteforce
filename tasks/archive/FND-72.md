---
id: "FND-72"
title: "vk_restart_swapchain сбрасывает staging-буфер команд без сброса содержимого"
status: completed
effort: s
tags: ["fnd", "vulkan"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
vk_restart_swapchain сбрасывает staging-буфер команд без сброса содержимого - ожидающие заливки текстур теряются, следующий сброс сабмитит невалидный буфер (смена r_bloom, r_renderScale в RE_BeginFrame)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_swapchain.cpp:36-40; tr_cmds.cpp:657-809
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-03; рабочий ключ V03). Тяжесть: потерянные загрузки. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 03.12: vk_flush_staging_buffer(qfalse) перед vk_wait_idle() и vkResetCommandBuffer в vk_restart_swapchain и vk_restart_presentation + assert staging_buffer.offset==0; commit 4090b165
