---
id: "WLD-06"
title: "GPU culling: compute + indirect + HiZ two-phase"
status: cancelled
effort: xl
tags: ["wld", "мир"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
GPU culling: compute + indirect + HiZ two-phase
- **§:** ф9
- **Источник:** роадмап §9
- **Источник кода:** ПРОВЕРЕНО: zeux/niagara (MIT) — GPU-отсечение, конусное, indirect, two-phase

## Заметки
- ПОСЛЕДНИМ: в SP культинг сейчас не главный потребитель CPU. Перекрывается с WLD-01/02 - при планировании свести
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: единственный compute-шейдер в дереве - code/rd-vulkan/shaders/glsl/normalmap.comp, и единственный vkCmdDispatch - code/rd-vulkan/vk_normalmap.cpp:315; grep по "HiZ|occlusion cull|compute cull" пуст. Indirect-рисование есть (tr_backend.cpp:854 "vkCmdDrawIndexedIndirect(..., vk.cmd->indirect_buffer, ...)"), но буфер заполняется с CPU - vk_shade_geometry.cpp:1106 создаёт его с VK_BUFFER_MEMORY_HOST_WRITE.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: compute-отсечения нет, indirect-буфер заполняется с CPU; заметка уже требует свести с WLD-01/02 при планировании. Коммит 4b093df9 — ревизия XL, а не работа.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «1. снимаем обе»): two-phase Hi-Z GPU culling — оверкилл (yavin1b.dfw = 68 кластеров/110 поверхностей, CPU clusterBvh уже работает, WLD-07 убирает эмуляцию в прямой VBO/IBO). Учитываем будущий рост детализации геометрии/пропов: возвращаться только если реальный GPU-профиль после детализации покажет узкое место в CPU-отсечении.
