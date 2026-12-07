---
id: "FND-51"
title: "Результаты unzOpenCurrentFile/unzSetOffset и FS_Read в FS_ReadFile не"
status: cancelled
effort: m
tags: ["fnd", "файлы"]
phase: "1 Фундамент"
cancelled_at: 2026-12-07
---

## Задача
Результаты unzOpenCurrentFile/unzSetOffset и FS_Read в FS_ReadFile не проверяются - битая запись zip возвращается «успехом» с неинициализированной памятью; CRC не проверяется
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/files.cpp:1934-1937,2258,3023
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-02; рабочий ключ C02). Тяжесть: мусор вместо данных. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 30.11 (REG-CLEAN): добавить утечку inflate при FS_Seek в pk3 (files.cpp:2258-2259, нет unzCloseCurrentFile).
- 07.12 (СЛОВО ВЛАДЕЛЬЦА 07.12, аудит костылей проход 2): латание minizip/pk3 чтения в files.cpp не нужно — уходит с переходом на .dfpack (VFS-02).
