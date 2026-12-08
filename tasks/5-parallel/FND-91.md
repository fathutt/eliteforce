---
id: "FND-91"
title: "Починить 3 бага RmlUi: GetElapsedTime без Com_Milliseconds, 16-bit индексы и RemoveContext"
status: pending
effort: s
tags: ["fnd", "интерфейс"]
phase: "1 Фундамент"
---

## Задача
Пачка фиксов RmlUi: (1) FND-91 — заменить Com_Milliseconds() в Df3RmlSystemInterface::GetElapsedTime() на com_frameTime/cls.realtime (не качать события мимо DET-03); (2) FND-94 — проверять vertices.size() <= 0xFFFF и границы индексов в CompileGeometry (cl_rml_render.cpp:75); (3) BEN-35 — вызывать Rml::RemoveContext перед Rml::Shutdown в CL_RmlShutdown (убрать течь мета-объектов на выходе)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/ui/rml/cl_rml.cpp; src/ui/rml/cl_rml_render.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\client.md 6; рабочий ключ K06). Тяжесть: детерминизм. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): укрупнена пачка по RmlUi — влиты FND-94 и BEN-35.
