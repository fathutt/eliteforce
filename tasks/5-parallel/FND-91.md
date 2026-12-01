---
id: "FND-91"
title: "GetElapsedTime RmlUi через Com_Milliseconds - снимает события с очереди и ленты"
status: pending
effort: s
tags: ["fnd", "интерфейс"]
phase: "1 Фундамент"
---

## Задача
GetElapsedTime RmlUi через Com_Milliseconds - снимает события с очереди и ленты журнала (класс DET-03)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/ui/rml/cl_rml.cpp:103; core/common.cpp:1200
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\client.md 6; рабочий ключ K06). Тяжесть: детерминизм. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
