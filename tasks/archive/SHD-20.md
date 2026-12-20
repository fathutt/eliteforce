---
id: "SHD-20"
title: "Режим debugview clay (альбедо 0.5, чистое PBR-освещение и тени) для проверки"
status: completed
tags: ["shd", "рендер"]
completed_at: 2026-12-20
---

## Задача
Режим debugview clay (альбедо 0.5, чистое PBR-освещение и тени) для проверки светотени без шума текстур
- **Источник:** Штурм 20.12.2026 (агентский комбайн + DoF/квиксейвы)
- **Файл:** assets/shaders/glsl/gen_frag.tmpl; src/render/vulkan/tr_init.cpp; tools/verify/smoke_headless.sh
- **Источник кода:** ours

## Заметки
- 20.12: Добавлен 23-й режим debugview clay в gen_frag.tmpl, tr_init.cpp и smoke_headless.sh (нейтральное альбедо 0.5 при полном PBR-освещении, AO, тенях и IBL). Синхронность 1:1 проверена check_debugviews.py, полоса smokedebug (23/23 вьюшек под lavapipe + Vulkan validation) PASS.
