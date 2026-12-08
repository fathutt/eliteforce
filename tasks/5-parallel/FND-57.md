---
id: "FND-57"
title: "Починить 2 бага files.cpp: проверка записи+fsync конфигов и канонизация/глубина FS_LooseWalk"
status: pending
effort: s
tags: ["fnd", "ядро"]
phase: "1 Фундамент"
---

## Задача
Пачка фиксов src/core/files.cpp + common.cpp + ctest: (1) FND-57 — липкий флаг ошибки записи + fflush/fsync/fclose в FS_FCloseFile/FS_WriteFile и отмена rename при сбое в Com_WriteConfigToFile; (2) FND-69 — канонизация // и ./ в индексе россыпи + лимит глубины обхода от цикла симлинков в FS_LooseWalk
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/files.cpp; src/core/common.cpp; src/core/cvar.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-08; client.md 8; рабочий ключ C08). Тяжесть: потеря конфига. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): укрупнена пачка по files.cpp — влита FND-69.
