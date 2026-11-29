---
id: "FND-07"
title: "G2_misc.cpp:406: запись intptr_t по невыровненному адресу (kor2)"
status: completed
effort: s
tags: ["fnd", "ghoul2"]
phase: "1 Фундамент"
---

## Задача
G2_misc.cpp:406: запись intptr_t по невыровненному адресу (kor2). Путь Ghoul2 сносится MDL-05, но UB сегодня
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/G2_misc.cpp:406
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R7). Тяжесть: UB (невыровненная запись). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- ПОДТВЕРЖДЕНО ПОВТОРОМ A2 05.10 (59 одиночных карт, сборка san на c6e07ce9): kor2.
- СДЕЛАНО 05.10, коммит 1623db71 (в main). CMiniHeap::MiniHeapAlloc выдаёт блоки по границе 16 байт: массив intptr_t шёл сразу за float[numVerts*5], и нечётное numVerts сдвигало его на 4. retail_san: vjun1 - без G2_misc (только 4 записи minizip), kor2 дальше не падает на этом месте. Гейт: policy release tests smoke smokejo smokesave smokejosave smokereplay smokejoreplay smokesaveleak smokescripta/b smokejoscripta/b smokecutscene smokejocutscene - зелёный.
