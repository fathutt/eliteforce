---
id: "SHD-03"
title: "Сэмплирование: матрица в u_global, множитель в light_frag"
status: completed
effort: m
tags: ["shd", "тени"]
---

## Задача
Сэмплирование: матрица в u_global, множитель в light_frag
- **§:** тени
- **Блокер:** SHD-02
- **Источник:** решение

## Заметки
- Стадия 3, наблюдаемое точное
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Сэмплирование сделано, множитель shadowFactor() применяется в light_frag. Отличие от формулировки строки: матрица лежит не в u_global, а в основном light-UBO (set VK_DESC_UNIFORM, MAIN_BINDING). ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_shade_geometry.cpp:1972-1997 "static void vk_set_shadow_params( vkUniform_t *uniform )" -> "Com_Memcpy( uniform->shadowRotation, backEnd.ori.modelMatrix, ... )"; шейдер: code/rd-vulkan/shaders/glsl/light_frag.tmpl:19-22 "mat4 shadowRotation; // vertex" и light_frag.tmpl:252 "out_color = (base * vec4(diffuse) + spec) * vec4(intens, 1.0) * shadowFactor();".
