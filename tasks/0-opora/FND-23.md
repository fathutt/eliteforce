---
id: "FND-23"
title: "qbLoadTransition остаётся true после ERR_DROP; ветка перехода с assert(0)"
status: pending
effort: s
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
---

## Задача
qbLoadTransition остаётся true после ERR_DROP; ветка перехода с assert(0) применяет состояние уровня, которое сама называет отброшенным; ветка sv_client.cpp:481 мертва
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/server/sv_ccmds.cpp:293-326; g_savegame.cpp:1380-1408
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S14; рабочий ключ S14). Тяжесть: неверное поведение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 30.11 (REG-CLEAN, P0): дополнить UAF живых строк level.clients[0] в ja/game/g_savegame.cpp:1396-1397 и перепутанным порядком OBJT/LVLC в jo:1192-1195 (A2611-18).
