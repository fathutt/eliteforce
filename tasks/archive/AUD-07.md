---
id: "AUD-07"
title: "Сверить 356 ENUM2STRING с .dfscript и описать блоки боя 2003 года"
status: completed
effort: m
tags: ["aud", "аудит"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Машинная сверка 356 ENUM2STRING (Q3_Interface.cpp) против переведённых .dfscript + точечная опись закомментированных блоков в wp_saber/AI_Jedi/bg_pmove в docs/DF3/Unfinished-2003.md
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/game/common/sim/Q3_Interface.cpp, docs/DF3/Unfinished-2003.md

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «9. по остальному ок, по 6 выключенным cvar 2003 пока только опись»): срез 2/2 разбиения AUD-04.
- 18.12: Выполнена машинная сверка всех 338 ENUM2STRING (Q3_Interface.cpp) против 3993 .dfscript файлов (выявлены мёртвая eventTable, SET_TACTICAL_SHOW/HIDE и 36 редких SET_* с 1-2 вызовами) и опись крупнейших закомментированных блоков боя в wp_saber/AI_Jedi/bg_pmove в docs/DF3/Unfinished-2003.md.
