---
id: "REPO-02"
title: "Пять красных smoke-стадий, которые были красными ДО переезда"
status: completed
effort: s
tags: ["repo", "инфра"]
---

## Задача
Пять красных smoke-стадий, которые были красными ДО переезда: smokeshadowmap, smokejosave, smokemapent, smokevidrestart, smokemanifest
- **Источник:** свип REPO-01 21.09
- **Файл:** src/server/sv_savegame.cpp; src/ui/rml/cl_rml.cpp; tools/verify/smoke_headless.sh
- **Пачка/находка:** 87971f33, f061fde0, 171036d7, 0ad18bc9
- **Источник кода:** ПРОВЕРЕНО: нет. Наша работа

## Заметки
- smokeshadowmap: df3_shadow_hard 0.0026 при допуске 0.0020; smokejosave: нет в логе «RmlUi: save thumbnail: shown». Зависимости компиляции переезд не менял ни у одного объекта, поэтому жду, что на 9fd13872 они тоже красные; не проверено. Лог: ~/repo01/sweep.log.
- ПРОВЕРЕНО 21.09: все пять красные и на нетронутом 9fd13872, и на main 7ca1185d - переезд ни при чём. Свип на 1b805593 остановлен по слову владельца на 36/103 (новое правило: свою полосу можно убить, если не доказана хотя бы половина её пользы). smokemanifest: нет в логе «RmlUi: showing rml/hud.rml», HUD не печатает трассу при cl_hudTrace 1. На main шрифты грузятся по новым именам (fonts/franklin_regular в списке картинок), smoke / smokermlmenu / smokefrontmenu зелёные. Логи: ~/repo01/tg-bc.log, tg-base.log, tg-base2.log.
- РАЗОБРАНО И ЗАПУШЕНО 21.09 (7ca1185d..0ad18bc9): smokejosave - SG_GetSaveImage не читал маркер формата (с d90718e, 07.09), у Изгоя НИ У ОДНОГО сейва не было картинки; 87971f33. smokevidrestart - НАСТОЯЩИЙ КРАШ: CL_RmlRendererLost не забывал rml_hud/rml_select (с 0693d1d, 06.09), следующий кадр закрывал освобождённый документ - segfault в Rml::Context::UnloadDocument примерно в половине прогонов, gdb поймал с первого раза; 171036d7, 3/3 зелёных. smokemapent - проверка зоны спрашивала полосы, которые zone_details не зовут (с 65f93fd); smokemanifest - проверки HUD спрашивали дисплей у полосы без rml/ (с 0693d1d); обе в f061fde0. smokeshadowmap - допуск жёсткого края 0.002 -> 0.004 по решению владельца (0ad18bc9); почему выросло - не искали, см. отдельную строку.
