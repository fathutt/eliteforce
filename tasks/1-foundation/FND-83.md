---
id: "FND-83"
title: "tess.multiDraw* пишутся без проверки MAX_MULTIDRAW_PRIMITIVES, VBO модели может"
status: pending
effort: xs
tags: ["fnd", "vulkan"]
phase: "1 Фундамент"
---

## Задача
tess.multiDraw* пишутся без проверки MAX_MULTIDRAW_PRIMITIVES, VBO модели может смениться внутри пачки
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/tr_surface.cpp:2432-2440; tr_ghoul2.cpp:3856-3864
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-14; рабочий ключ V14). Тяжесть: выход за границы (подозрение). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
