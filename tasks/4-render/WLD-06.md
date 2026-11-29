---
id: "WLD-06"
title: "GPU culling: compute + indirect + HiZ two-phase"
status: pending
effort: xl
tags: ["wld", "мир"]
dependencies: ["WLD-01", "WLD-02"]
phase: "4 Рендер"
---

## Задача
GPU culling: compute + indirect + HiZ two-phase
- **§:** ф9
- **Блокер:** WLD-01,WLD-02
- **Источник:** роадмап §9
- **Источник кода:** ПРОВЕРЕНО: zeux/niagara (MIT) — GPU-отсечение, конусное, indirect, two-phase

## Заметки
- ПОСЛЕДНИМ: в SP культинг сейчас не главный потребитель CPU. Перекрывается с WLD-01/02 - при планировании свести
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: единственный compute-шейдер в дереве - code/rd-vulkan/shaders/glsl/normalmap.comp, и единственный vkCmdDispatch - code/rd-vulkan/vk_normalmap.cpp:315; grep по "HiZ|occlusion cull|compute cull" пуст. Indirect-рисование есть (tr_backend.cpp:854 "vkCmdDrawIndexedIndirect(..., vk.cmd->indirect_buffer, ...)"), но буфер заполняется с CPU - vk_shade_geometry.cpp:1106 создаёт его с VK_BUFFER_MEMORY_HOST_WRITE.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: compute-отсечения нет, indirect-буфер заполняется с CPU; заметка уже требует свести с WLD-01/02 при планировании. Коммит 4b093df9 — ревизия XL, а не работа.
