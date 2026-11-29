---
id: "FND-31"
title: "Строковые члены не обязаны кончаться NUL (сырой memcpy), то же для строк из"
status: completed
effort: s
tags: ["fnd", "icarus"]
phase: "1 Фундамент"
---

## Задача
Строковые члены не обязаны кончаться NUL (сырой memcpy), то же для строк из сейва
- **Источник:** находка 04.10 (аудит)
- **Файл:** BlockStream.cpp:182
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\icarus.md F-03; рабочий ключ I03). Тяжесть: чтение за границей. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит 84be9a9d (в main). Члены TK_STRING и TK_IDENTIFIER обязаны кончаться нулём, иначе блок отвергается. Гейт: policy release tests smoke smokejo smokescript smokejoscript smokescripta/b smokejoscripta/b - зелёный. Карты на san: academy1, yavin1, kejim_post, yavin_swamp - ни одного «a damaged block», ни одного «Script was not found». Правило сверено с данными до правки: все 2376 .ibi обеих игр (108264 члена, 58685 строк) укладываются в буфер, все строки кончаются нулём (c1004\ibicheck.py). Отказ на битом .ibi в работе не наблюдался - это фаззер шага C.
