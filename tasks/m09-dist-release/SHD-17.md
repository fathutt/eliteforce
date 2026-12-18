---
id: "SHD-17"
title: "Прогрев Vulkan PSO при загрузке уровня в df3Jobs и перевод vk_pipelines.cpp на"
status: pending
effort: m
tags: ["shd", "рендер"]
phase: "m09-dist-release"
---

## Задача
Прогрев Vulkan PSO при загрузке уровня в df3Jobs и перевод vk_pipelines.cpp на thread-local билдеры вместо static-буферов: убрать микрофризы первого кадра от ленивой компиляции пайплайнов
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** src/render/vulkan/vk_pipelines.cpp; src/render/vulkan/tr_world.cpp
- **Источник кода:** ours

## Заметки
- 18.12 (Аудит #3 P1): vk.pipelineCache уже подключён ко всем пайплайнам; параллельный прогрев всех shader-комбинаций уровня на загрузке закроет остаточные хитчи.
