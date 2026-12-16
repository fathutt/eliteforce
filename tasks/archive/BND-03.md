---
id: "BND-03"
title: "Включить core Vulkan 1.3 dynamic states и хэш ключа пайплайнов"
status: completed
effort: s
tags: ["bnd", "рендер"]
phase: "m05-render-core"
completed_at: 2026-12-16
---

## Задача
Перевести пайплайны на core Vulkan 1.3 dynamic states (CULL_MODE, FRONT_FACE, DEPTH_TEST/WRITE/COMPARE без EDS3/fallback) и заменить линейный memcmp в vk_pipelines.cpp на битовый ключ с хэш-таблицей
- **§:** ф5
- **Источник:** роадмап §3.6
- **Источник кода:** ИСТОЧНИК — СТАНДАРТ/СТАТЬЯ 08.09: EDS3 и graphics pipeline library — ФИЧИ Vulkan, а не наши приёмы. Сжатие ключа пайплайна — упаковка битов, задача на полдня после того, как фичи включены
- **Файл:** src/render/vulkan/vk_pipelines.cpp

## Заметки
- ~800-1500 объектов -> ~60-100. Обязателен fallback: EDS3 не core в 1.3, поддержка пофичевая
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_pipelines.cpp:1027 "VkDynamicState dynamic_state_array[3] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS };" — ни одного EDS/EDS3-состояния; code/rd-vulkan/vk_local.h:213 "#define MAX_VK_PIPELINES ((1024 + 128)*2)".
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность низкая. ОСНОВАНИЕ: Сверка 27.08: динамических состояний только viewport/scissor/depth bias, EDS3 нет; оценка «~800-1500 объектов» снята до ленивого создания конвейеров (SHD-14) — проверить число.
- 08.12: BND-02 снята, перевязано на MAT-04.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): SHD-14 уже сделан, EDS3 с fallback избыточен после MAT-04 — урезано до S.
- 16.12: включены core Vulkan 1.3 dynamic states (CULL_MODE, FRONT_FACE, DEPTH_TEST_ENABLE, DEPTH_WRITE_ENABLE, DEPTH_COMPARE_OP) в vk_pipelines.cpp + кэшированное выставление в vk_bind_pipeline (vk_shade_geometry.cpp). Линейный memcmp по Vk_Pipeline_Def заменён на битовый 128-битный ключ (vk_pipeline_key.h) + хэш-таблицу PSO-кэша (разные cull/mirror/depth делят один VkPipeline); добавлен юнит-тест vk_pipeline_key_test.
