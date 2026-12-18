---
id: "AST-39"
title: "Бюджет VRAM и стриминг мипов KTX2/BC7 на базе VMA"
status: completed
effort: m
tags: ["ast", "рендер"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Бюджет VRAM и стриминг мипов KTX2/BC7 на базе VMA: выгрузка старших мипов по LRU и учёт лимита видеопамяти на больших ремастер-уровнях
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** src/render/vulkan/tr_image.cpp; src/render/vulkan/vk_memory.cpp
- **Источник кода:** ours

## Заметки
- 18.12 (Аудит #3 P2): сейчас текстуры загружаются целиком без бюджетного контроля; понадобится при переходе всех уровней на 2K/4K PBR-текстуры.
- 18.12: Реализован бюджет VRAM и LRU/MRU мип-стриминг KTX2/BC7 на базе VMA (VK_EXT_memory_budget, vk_vram_budget.h, r_vramBudgetMB/r_mipStreaming/r_mipStreamMinDim, vramstats, штамп frameUsed в PBR-дескрипторах, BC4..BC7 в imagelist, vk_vram_budget_test + Vulkan validation probe).
