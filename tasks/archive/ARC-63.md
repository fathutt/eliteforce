---
id: "ARC-63"
title: "cg_event.cpp: как показывается текст подобранного оружия"
status: completed
effort: s
tags: ["arc", "ui"]
---

## Задача
cg_event.cpp: как показывается текст подобранного оружия
- **Источник:** разбор 15.09
- **Файл:** games/{jo,ja}/cgame/cg_event.cpp
- **Пачка/находка:** 51e331c

## Заметки
- СДЕЛАНО 15.09, вариант Академии по твоему ответу. Четыре куска, которых у Изгоя не было: поле cg.weaponPickupTextTime в cg_local.h, сброс в cg_main.cpp рядом с missionInfoFlashTime, cvar cg_WeaponPickupText и таймер +5000 вместо Com_Printf в cg_event.cpp, отрисовка в конце CG_Draw2D. Два написания взяты НЕ у Академии сознательно: CG_ScreenWidth() вместо SCREEN_WIDTH (это функция, которая знает про ультраширокий экран) и gi.Cvar_VariableStringBuffer — трапа cgi_ с таким именем не существует, а именно так пишет собственный cg_info.cpp Изгоя. Префикс строки остаётся поглавным (ARC-65). Пара НЕ сведена: cg_event.cpp ждёт ARC-60 (подпись FxScheduler::PlayEffect), cg_media.h (шаги) и путь удара оружия машины. ГЛАЗАМИ: посмотреть, не лезет ли текст на HUD.
