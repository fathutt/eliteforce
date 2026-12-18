---
id: "SHD-17"
title: "Прогрев Vulkan PSO при загрузке уровня в df3Jobs и перевод vk_pipelines.cpp на"
status: completed
effort: m
tags: ["shd", "рендер"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Прогрев Vulkan PSO при загрузке уровня в df3Jobs и перевод vk_pipelines.cpp на thread-local билдеры вместо static-буферов: убрать микрофризы первого кадра от ленивой компиляции пайплайнов
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** src/render/vulkan/vk_pipelines.cpp; src/render/vulkan/tr_world.cpp
- **Источник кода:** ours

## Заметки
- 18.12 (Аудит #3 P1): vk.pipelineCache уже подключён ко всем пайплайнам; параллельный прогрев всех shader-комбинаций уровня на загрузке закроет остаточные хитчи.
- 18.12: файловые static-буферы vertex input в vk_pipelines.cpp заменены на стековый VkVertexInputBuilder; vk_census/vk_debug/get_mdxm_stride сделаны потокобезопасными; выделен noexcept vk_compile_pipeline_raw; добавлен параллельный load-time прогрев PSO через df3Jobs в RE_EndRegistration с дедупликацией (PlanPrewarmBatch в vk_pipeline_key_test PASS).
