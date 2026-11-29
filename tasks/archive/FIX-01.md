---
id: "FIX-01"
title: "cg_camera.cpp:1889 — чтение по отрицательному индексу"
status: completed
effort: s
tags: ["fix", "дефекты"]
---

## Задача
cg_camera.cpp:1889 — чтение по отрицательному индексу
- **§:** 5
- **Источник:** найдено попутно

## Заметки
- Серверный двойник в g_roff.cpp проверяет корректно
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Чтение по [-1] починено, условие теперь && с явной проверкой mStartNote != -1, и в коде записано ровно то наблюдение про серверный двойник, что стоит в заметке. Строка съехала с 1889 на 1975 (файл вырос до 2042 строк); в games/jo/cgame/cg_camera.cpp этого кода вообще нет. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_camera.cpp:1972-1975 — "// && and not
- : with no note track mStartNote is -1, and a frame that // has notes recorded but no start index would index [-1]. The server // side of the same file gets this right. / if ( data->mStartNote != -1 && data->mNumNotes )".
