---
id: "FND-44"
title: "JA DeleteIcarusID пишет -1 вместо ICARUS_INVALID (0) - InitEntity/CreateIcarus"
status: pending
effort: s
tags: ["fnd", "icarus"]
phase: "1 Фундамент"
---

## Задача
JA DeleteIcarusID пишет -1 вместо ICARUS_INVALID (0) - InitEntity/CreateIcarus отказываются, affect молча пропадает
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/ja/icarus/IcarusImplementation.cpp:233,266; g_client.cpp:2542
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\icarus.md F-16; рабочий ключ I16). Тяжесть: неверное поведение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
