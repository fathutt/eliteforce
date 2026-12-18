---
id: "WLD-09"
title: "Аудит бесшовных переходов (NO-LOAD-SEAM) и Walk-and-Talk комлинков в JO/JA"
status: completed
effort: m
tags: ["wld"]
phase: "m10-remaster-ja"
completed_at: 2026-12-18
---

## Задача
Гарантировать отсутствие чёрных фейдов и экранов загрузки на внутрипланетных стыках JA (hoth2->hoth3, vjun1->vjun2->vjun3, taspir1->taspir2, kor1->kor2) и на 10 склеенных .dfw JO + правило MATCH-EXIT-TO-SPAWN после .roq. Перевести длинные монологи JO (11LAC007/11LAC019, 04PR2001) и комлинки (JO_025-030, JO_038-043) в неблокирующий Walk-and-Talk (CHAN_VOICE_GLOBAL без захвата камеры).
- **Источник:** screenplay-to-engine-tasks.md (17.12, P1 #7); DF-Shared-Seamless-Transitions.md
- **Файл:** data/{ja,jo}/scripts/, src/game/common/

## Заметки
- 18.12: починена подгрузка .def-субтитров для всех 10 склеенных миров JO (cg_media.h/cg_game_tables.h/cg_servercmds.cpp); убраны чёрные camera_fade на всех 12 внутрипланетных стыках JO; монологи 04PR2001/11LAC007/11LAC019 и комлинки JO_023..030/038..043 переведены в неблокирующий Walk-and-Talk (CHAN_VOICE_GLOBAL).
