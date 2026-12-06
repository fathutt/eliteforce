---
id: "FND-58"
title: "Cmd_TokenizeString токенизирует неусечённый ввод в статический"
status: completed
effort: xs
tags: ["fnd", "ядро"]
phase: "1 Фундамент"
completed_at: 2026-12-06
---

## Задача
Cmd_TokenizeString токенизирует неусечённый ввод в статический cmd_tokenized[9216]; строка запуска - до 16 КБ
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/cmd.cpp:354,508
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-09; рабочий ключ C09). Тяжесть: переполнение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 06.12: закрыто в пачке FIX-AUDIT-2, commit ac55db6c (Cmd_TokenizeString2 токенизирует из усечённого cmd_cmd и держит границы textOut < textOutEnd; проверено красным на san +set fnd58test <12000 x>).
