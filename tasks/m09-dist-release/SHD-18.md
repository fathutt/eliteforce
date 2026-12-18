---
id: "SHD-18"
title: "Горячая перезагрузка .spv шейдеров через file_watcher"
status: pending
effort: s
tags: ["shd", "инструменты"]
phase: "m09-dist-release"
---

## Задача
Горячая перезагрузка .spv шейдеров через file_watcher (восстановление двойной отмены HW-05/HW-08): отслеживание assets/shaders/spv/, пересборка VkShaderModule и сброс зависимых PSO в dev-сборках
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** src/render/vulkan/vk_pipelines.cpp; src/core/file_watcher.cpp
- **Источник кода:** ours

## Заметки
- 18.12 (Аудит #4): HW-05 и HW-08 отменили друг друга со ссылкой друг на друга; file_watcher (ENG-14) уже работает в движке, осталось подключить watcher на .spv.
