---
id: "GPU-05"
title: "Починить Q_min для r_maxpolys/polyverts и сделать громкими дропы polys/refEnts/dlights"
status: completed
effort: xs
tags: ["gpu", "частицы"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Исправить Q_min -> Q_max в tr_init.cpp:2221-2222 и добавить громкие троттлируемые предупреждения при переполнении polys, refEntities и dlights в tr_scene.cpp:172,241,419
- **§:** ф7
- **Источник:** роадмап §5.3
- **Эпик: разбор:** переполнение молча дропается - громкий отказ
- **Файл:** src/render/vulkan/tr_init.cpp; src/render/vulkan/tr_scene.cpp

## Заметки
- Комментарий в коде: happens a lot with high fighting scenes and particles
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Молчаливый дроп и авторский комментарий на месте, но числа в строке уже не те: константы MAX_POLYS 2048 в дереве нет, лимит задаётся cvar'ом r_maxpolys и жёстко зажат сверху значением 600 (Q_min), то есть поднять его через cvar нельзя. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_scene.cpp:172-180 "if ( r_numpolyverts + numVerts >= max_polyverts
- r_numpolys >= max_polys ) { /* ... but it happens a lot with high fighting scenes and particles ... */ CL_RefPrintf( PRINT_DEVELOPER, ... ); return; }"; но code/rd-vulkan/tr_init.cpp:311 "#define DEFAULT_MAX_POLYS 600" и tr_init.cpp:1860 "max_polys = Q_min( r_maxpolys->integer, DEFAULT_MAX_POLYS );", а сама константа мертва: tr_local.h:3253 "srfPoly_t *polys;//[MAX_POLYS];".
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: Числа в заголовке неверны: MAX_POLYS 2048 мёртв, лимит — r_maxpolys, зажатый Q_min до DEFAULT_MAX_POLYS 600; молчаливый дроп на месте (tr_scene.cpp, только PRINT_DEVELOPER). ПРАВКА: «r_maxpolys зажат DEFAULT_MAX_POLYS 600 и переполнение молча дропается: снять зажим и сделать счётчик дропов громким (src/render/vulkan/tr_init.cpp, tr_scene.cpp)».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «MAX_POLYS 2048: при переполнении молча дропает»
- АУДИТ 04.10 (audD\vulkan.md): так же молча отбрасываются динамические источники света и refEntities (tr_scene.cpp:242, 419).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач): «да»): сжато до XS (~20 строк, громкий отказ по всем 3 лимитам сцены).
- 17.12: Fixed Q_min->Q_max for r_maxpolys/r_maxpolyverts in tr_init.cpp and added throttled PRINT_WARNING drop counters for polys, refEntities, and dlights in tr_scene.cpp.
