---
id: "FND-20"
title: "Починить 3 бага sv_savegame.cpp: валидация cvar, SaveGameComment и sLastSaveFileLoaded"
status: completed
effort: s
tags: ["fnd", "сохранения"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Пачка фиксов src/server/sv_savegame.cpp + ctest: (1) FND-20 — ограничить iCount и выставлять только существующие CVAR_SAVEGAME|CVAR_USERINFO без force; (2) FND-26 — обнулить буфер + Q_strncpyz в SG_StoreSaveGameComment вместо 64-байт memmove; (3) FND-28 — выставлять sLastSaveFileLoaded только после успешного ReadLevel
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/server/sv_savegame.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S11; рабочий ключ S11). Тяжесть: неверное поведение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): укрупнена пачка по sv_savegame.cpp — влиты FND-26 и FND-28.
- 17.12: SG_ReadCvars ограничен 1024 + Cvar_SetSavegame (только существующие CVAR_SAVEGAME|CVAR_USERINFO без ROM/INIT/CHEAT), SG_StoreSaveGameComment переведён на Q_strncpyz, sLastSaveFileLoaded обновляется только после успешного ReadLevel (из локальной копии имени).
