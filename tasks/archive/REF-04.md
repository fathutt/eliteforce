---
id: "REF-04"
title: "Волна R4 (консолидация движка)"
status: completed
effort: l
tags: ["ref", "архитектура-/-консолидация"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Волна R4 (консолидация движка): снос мёртвого слоя Ghoul2 (tr_dfo.cpp ~3k LOC + cl_ragdoll.cpp, перевод cl_rml_model на прямой DFO, единые ожоги/позы/тени), снос мёртвого OpenJK/JA/Force Powers кода (saved_game, script_vm/dfscript_code, tri_coll_test, snd_dsp, Force Powers в cl_input/cl_ui/api, тройная компиляция dfscript.cpp, мёртвые JA-скрипты tools/), перенос тумана/атмосферы и r_visorHitChromatic из cvar-хаков в refdef_t, снятие Q3 сетевого/сисколлового театра (59 мёртвых Trap), вынос реверба карт из cg_main.cpp в campaign.dfscript
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «подтверждаю. ... не подключенные фичи подключаем, включая траву и обломки от взрывов»

## Заметки
- 28.12: СЛОВО ВЛАДЕЛЬЦА: «думаю, префиксы ef2_ можно уже опустить - ничего другого у нас не планируется. и заодно можно переименовать exe и переписать ридми»; «думаю, мы и движку сделаем ребрендинг. и заточим его сильнее под наши специфики»; «пусть будет Hazard Engine» — включаем ребрендинг в Hazard Engine, сброс префиксов ef2_, переименование exe и новый README.md.
- 28.12: закрыта волна R4 и ребрендинг в Hazard Engine (commits 6bfa8cdb, 8a3b9665): удалено -8036 LOC мёртвого слоя Ghoul2/cl_ragdoll/cl_animnames/tri_coll_test/saved_game/JA Force Powers и 59 мёртвых CG_* сисколлов; height fog и visorHitChromatic перенесены из cvar-хаков в refdef_t; реверб карт вынесен в ambient_set в games/ef{1,2}/campaign.dfscript; CL_AdjustTimeDelta упрощён под 0-ping локальный сервер; сброшены префиксы ef2_ (src/game/fgame, src/game/cgame, sv_engine/hz_server/hz_world_col/hz_diag), бинари переименованы в hazard/hazard.exe + hazard_game, переписан README.md. 157/157 ctest, все CI-гейты и живой Vulkan r_validation=1 на EF1+EF2 (0 VUID, 0 утечек) PASS.
