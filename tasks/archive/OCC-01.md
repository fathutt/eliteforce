---
id: "OCC-01"
title: "Окклюзионные запросы на Vulkan"
status: cancelled
effort: m
tags: ["occ", "рендер"]
cancelled_at: 2026-09-08
---

## Задача
Окклюзионные запросы на Vulkan
- **Источник:** аудит Warzone 31.08
- **Источник кода:** ПОГЛОЩЕНА 08.09: two-phase культинг по пирамиде глубины (WLD-06, niagara MIT) закрывает ту же потребность и лучше. Окклюзионные запросы не нужны

## Заметки
- У нас тяжёлый оклюжен - открытый пункт. В Warzone tr_occlusion.cpp (800 строк) делает это через GL_SAMPLES_PASSED и glMultiDrawElementsIndirect; вулкановский эквивалент - VK_QUERY_TYPE_OCCLUSION, vkCmdBeginQuery, vkCmdDrawIndexedIndirect. Читать стоит НЕ ради вызовов, а ради расписания: когда выдавать запрос, сколько кадров задержки терпеть, что делать с промахом. Кода не берём: рендерер Warzone на OpenGL, а 136 его файлов не имеют лицензионного заголовка вообще. Блокирует MAP-01c. Разбор: claude/JKX-Warzone-Audit.md
- 08.09 ПЕРЕОЦЕНКА — СВЕСТИ: Часть работы WLD-01.
