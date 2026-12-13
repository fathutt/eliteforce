---
id: "NAV-01"
title: "Перевести NPC на Detour dtNavMeshQuery и снести 13.6k LOC g_nav*"
status: completed
effort: l
tags: ["nav", "ai"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Подключить dtNavMeshQuery по .dfnav (NAV-03), перевести поиск пути NPC обеих игр, проверить save/load (FIX-61) и полностью снести 13 580 LOC старой навигации src/game/{ja,jo}/sim/g_nav*.cpp
- **Источник:** аудит Warzone 31.08
- **Источник кода:** ПРОВЕРЕНО: recastnavigation (zlib) + образец интеграции в id Tech 3 — OpenMoHAA code/fgame/navigation_recast_* 8847 строк, GPLv2

## Заметки
- Самая ценная вещь во всём Warzone для JKA - настоящая навигационная сетка. Лицензия zlib (Mikko Mononen), полностью совместима: 'Permission is granted to anyone to use this software for any purpose, including commercial applications'. БРАТЬ ИЗ РЕПОЗИТОРИЯ МОНОНЕНА, не из Warzone. А вот codemp/navlib (3964 строки) стоит прочитать как ОБРАЗЕЦ - готовый пример, как Detour прикручивается к серверу Jedi Academy: конвертация BSP в геометрию, загрузка/сохранение, редактирование, отладочная отрисовка. Не код - образец. Разбор: claude/JKX-Warzone-Audit.md
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. git grep -ril 'recast|detour|dtNavMesh' по code games tools third_party — ноль; ретейловые .nav живы: games/jo/game/g_navigator.cpp:572 maps/%s.nav.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Recast/Detour в дереве нет (сверка 13.09); по состоянию NAV-01 — принятая замена обеих навигаций. zlib без Apache, LIC-01 соблюдён. codemp/navlib — путь в чужом дереве (Warzone), а не наш старый путь. Ретейловый .nav по RETAIL-FREE сносится последним, после замера AI-02.
- 27.10: СЛОВО ВЛАДЕЛЬЦА 27.10 (DF2): «Берём Detour» — DF2 тоже переходит на Recast/Detour (ENG-13/14/15, AI-08, CUT-08), навмеш строит их конвертер при сборке уровня; просят общий код и формат, а не две обвязки. У нас интеграции нет (Recast/Detour в дереве — 0, сверка 27.10); ответ — записка temp/df2/from-df3-27-10.md: DF3 возьмёт обвязку и формат навмеша у DF2 копией, как .dfo.
- 30.11 (REG-CLEAN, влито FIX-61): добавить проверку выхода после save/load в критерий приемки NAV-01.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): разбито на NAV-02 (S, вендоринг+.dfnav) -> NAV-03 (M, генератор в df3convert) -> NAV-01 (L, рантайм+снос 13.6k g_nav*).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): влита AI-02 — критерий приёмки NAV-01 включает проход NPC по .dfnav к точкам на yavin1b.dfw под --null-gpu (без бенчмарка старого g_navigator).
- 13.12: внедрён единый Detour рантайм src/game/common/sim/g_nav_detour.{h,cpp} + g_nav.{h,cpp} + cgame/cg_nav_debug.h для JA и JO (level/<map>.dfnav с прямым фоллбэком, сохранены waypoint_navgoal* TAG_Add, сброс waypoint на загрузке сейва FIX-61, убран Com_IsOutcast ConnectNavs в sv_init.cpp 61->60); снесены все 12 легаси g_nav*/cg_nav_debug.h (-13579 LOC) и мёртвый rufl/hfile.{h,cpp} (-480 LOC); починен живой ASan heap-buffer-overflow cm.shaders +1 в cm_dfw.cpp:468 (+регрессия cm_dfw_test); тест nav_runtime_test (18/18, мутация rc=1); живая приёмка san --null-gpu yavin1b.dfw + yavin1b.dfnav + save/load (npc_roshFollow 974.3u до сейва + 74.7u после загрузки до wp_rosh1 dist=18.2u, 0 ASan/UBSan/LSan); 26-ступенчатый гейт PASS (вкл. smokenav 1s и smokejonav 1s dy=376.9); commit c6ec8bb4.

## Итог
- Внедрён единый Detour `dtNavMeshQuery` рантайм для JA и JO (`src/game/common/sim/g_nav_detour.{h,cpp}`, `g_nav.{h,cpp}`, `cgame/cg_nav_debug.h`), снесены 12 легаси-файлов `g_nav*`/`cg_nav_debug.h` (`-13 579` LOC) и `rufl/hfile.{h,cpp}` (`-480` LOC), снята ветка `Com_IsOutcast()` в `sv_init.cpp`, починен живой ASan heap-buffer-overflow `cm.shaders +1` в `cm_dfw.cpp:468`.
- Пройдены `nav_runtime_test` (`18/18`), живая приёмка `san --null-gpu` `yavin1b.dfw`+`yavin1b.dfnav` + save/load (`FIX-61`/`AI-02`: `npc_roshFollow` `974.3u` до сейва + `74.7u` после загрузки до `wp_rosh1`, `0` ASan/UBSan/LSan) и 26-ступенчатый гейт (`smokenav` + `smokejonav` `1s`, `dy=376.9`). Коммит: `c6ec8bb4`.
