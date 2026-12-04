---
id: "FND-23"
title: "qbLoadTransition остаётся true после ERR_DROP; ветка перехода с assert(0)"
status: completed
effort: s
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
completed_at: 2026-12-04
---

## Задача
qbLoadTransition остаётся true после ERR_DROP; ветка перехода с assert(0) применяет состояние уровня, которое сама называет отброшенным; ветка sv_client.cpp:481 мертва
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/server/sv_ccmds.cpp:293-326; g_savegame.cpp:1380-1408
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S14; рабочий ключ S14). Тяжесть: неверное поведение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 30.11 (REG-CLEAN, P0): дополнить UAF живых строк level.clients[0] в ja/game/g_savegame.cpp:1396-1397 и перепутанным порядком OBJT/LVLC в jo:1192-1195 (A2611-18).
- 04.12: сброс qbLoadTransition в SG_Shutdown и через df3::ScopeGuard в SV_LoadTransition_f; удалена мёртвая ветка sv_client.cpp:481; в едином ReadLevel убран assert(0), передаётся NULL вместо &level.clients[0] (снят UAF A2611-18), объединён блок GCLI (0 warning в Release); порядок OBJT/LVLC уже единый после ARC-03b; commit c95458b4
