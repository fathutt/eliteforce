---
id: "FND-53"
title: "zpath[256] в FS_ReturnPath через dir <длинный путь>; path[-1] на пустом пути"
status: completed
effort: xs
tags: ["fnd", "файлы"]
phase: "1 Фундамент"
completed_at: 2026-12-06
---

## Задача
zpath[256] в FS_ReturnPath через dir <длинный путь>; path[-1] на пустом пути
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/files.cpp:3249,3360
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-04; рабочий ключ C04). Тяжесть: переполнение стека. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 06.12: закрыто в пачке FIX-AUDIT-2, commit 26e66c8b (ограничен FS_ReturnPath по sizeof(zpath), отказ при pathLength >= MAX_ZPATH, гард pathLength > 0 перед path[pathLength - 1]; проверено красным на san с fdir "*.cfg" и dir <300 a>/x).
