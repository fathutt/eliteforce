---
id: "FND-66"
title: "GenericParser2: // сразу после /* */ читается токенами; isspace/tolower на"
status: cancelled
effort: xs
tags: ["fnd", "ядро"]
phase: "1 Фундамент"
cancelled_at: 2026-12-08
---

## Задача
GenericParser2: // сразу после /* */ читается токенами; isspace/tolower на знаковом char - UB (и в stringed_ingame.cpp, files.cpp:359)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/GenericParser2.cpp:45,85
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-17; рабочий ключ C17). Тяжесть: UB. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 07.12 (аудит проход 2): не латать CGenericParser2 — закрывается сносом CGenericParser2 при прямом .dfscript (новая задача FMT-*) и dffx (новая задача FX-*).
- 08.12: снято (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»). Перекрыто FMT-16 (прямой .dfscript для ext_data).
