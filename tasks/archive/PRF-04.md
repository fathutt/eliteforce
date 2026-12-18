---
id: "PRF-04"
title: "Добавить опциональный апскейлер AMD FSR 1.0 (EASU + RCAS, MIT) и Lanczos blit в"
status: completed
effort: s
tags: ["prf", "рендер"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Добавить опциональный апскейлер AMD FSR 1.0 (EASU + RCAS, MIT) и Lanczos blit в постпроцесс Vulkan для комфортного 5120x1440 с опцией в настройках рендера
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** assets/shaders/glsl/; src/render/vulkan/vk_post.cpp; assets/rml/settings.rml
- **Источник кода:** FidelityFX FSR 1.0 (MIT)

## Заметки
- 18.12 (Аудит #4, забытый донор): MIT-совместим с GPLv2, ~200 строк GLSL; даёт качественный апскейл 0.67x-0.85x на ультрашироком 5120x1440.
- 18.12: Реализован опциональный пространственный апскейлер (AMD FSR 1.0 EASU+RCAS и 4x4 Lanczos2 в постпроцессе Vulkan, r_upscale/r_upscaleScale/r_fsrSharpness, пункты в меню Display, upscale_test + cl_options_test + Vulkan validation probe).
