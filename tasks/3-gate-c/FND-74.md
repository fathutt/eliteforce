---
id: "FND-74"
title: "vk_append_uniform/vk_push_uniform_global при переполнении возвращают 0xFFFFFFFF"
status: pending
effort: s
tags: ["fnd", "vulkan"]
phase: "1 Фундамент"
---

## Задача
vk_append_uniform/vk_push_uniform_global при переполнении возвращают 0xFFFFFFFF без запроса роста - это смещение доходит до привязки дескриптора (и у буфера костей)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_shade_geometry.cpp:1983-2021; tr_backend.cpp:594-1019
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-05; рабочий ключ V05). Тяжесть: неверное смещение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
