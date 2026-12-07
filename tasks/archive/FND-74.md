---
id: "FND-74"
title: "vk_append_uniform/vk_push_uniform_global при переполнении возвращают 0xFFFFFFFF"
status: completed
effort: s
tags: ["fnd", "vulkan"]
phase: "1 Фундамент"
completed_at: 2026-12-07
---

## Задача
vk_append_uniform/vk_push_uniform_global при переполнении возвращают 0xFFFFFFFF без запроса роста - это смещение доходит до привязки дескриптора (и у буфера костей)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_shade_geometry.cpp:1983-2021; tr_backend.cpp:594-1019
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-05; рабочий ключ V05). Тяжесть: неверное смещение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 07.12: 3aeebe6b: vk_reserve_uniform / vk_append_uniform / vk_push_uniform_global переведены на DF3_UniformRingReserve (рост буфера без возврата 0xFFFFFFFF), RB_GetBoneUboOffset возвращает 0 вместо ~0U, все dynamic offsets санитайзятся, RB_DrawItems делает early-return при ожидании роста (vk_draw_state_test).
