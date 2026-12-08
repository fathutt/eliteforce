---
id: "BND-03"
title: "EDS3 + сжатие ключа пайплайна"
status: pending
effort: l
tags: ["bnd", "рендер"]
phase: "4 Рендер"
dependencies: ["MAT-04"]
---

## Задача
EDS3 + сжатие ключа пайплайна
- **§:** ф5
- **Блокер:** MAT-04
- **Источник:** роадмап §3.6
- **Источник кода:** ИСТОЧНИК — СТАНДАРТ/СТАТЬЯ 08.09: EDS3 и graphics pipeline library — ФИЧИ Vulkan, а не наши приёмы. Сжатие ключа пайплайна — упаковка битов, задача на полдня после того, как фичи включены

## Заметки
- ~800-1500 объектов -> ~60-100. Обязателен fallback: EDS3 не core в 1.3, поддержка пофичевая
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_pipelines.cpp:1027 "VkDynamicState dynamic_state_array[3] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS };" — ни одного EDS/EDS3-состояния; code/rd-vulkan/vk_local.h:213 "#define MAX_VK_PIPELINES ((1024 + 128)*2)".
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность низкая. ОСНОВАНИЕ: Сверка 27.08: динамических состояний только viewport/scissor/depth bias, EDS3 нет; оценка «~800-1500 объектов» снята до ленивого создания конвейеров (SHD-14) — проверить число.
- 08.12: BND-02 снята, перевязано на MAT-04.
