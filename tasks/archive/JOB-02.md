---
id: "JOB-02"
title: "Стадия костей по сущностям в jobs (src/core/jobs.h)"
status: completed
effort: s
tags: ["job", "ghoul2"]
phase: "m05-render-core"
completed_at: 2026-12-16
---

## Задача
Стадия костей по сущностям в jobs (src/core/jobs.h) — только для скелета .dfo после MDL-05; G2_TransformGhoulBones не трогать
- **§:** ф3
- **Источник:** роадмап §4
- **Источник кода:** ПОГЛОЩАЕТСЯ ДРУГОЙ ЗАДАЧЕЙ: поглощается JOB-01: с планировщиком (enkiTS, zlib) распараллеливание bone-стадии — это ПРИМЕНЕНИЕ планировщика, а не отдельная подсистема. Отдельного источника не требует
- **Эпик: разбор:** кости в jobs, после MDL-05
- **Файл:** src/render/vulkan/tr_dfo.cpp; src/render/vulkan/tr_main.cpp; src/core/jobs.h

## Заметки
- G2_TransformGhoulBones по энтити независимы, 0.3-0.6 мс на 8-10 NPC
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_ghoul2.cpp:3483 `G2_TransformGhoulBones(ghoul2[i].mBlist,bolt, ghoul2[i],currentTime);` — вызовы идут последовательно в цикле по энтити; в code/ и shared/ ноль вхождений std::thread / pthread_create / SDL_CreateThread, job-системы нет. Цифра 0.3-0.6 мс — замер, чтением не проверяется.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Блокер JOB-03 снят (лист «Закрытые», «снято»), а доказательство 27.08 «job-системы нет» устарело — планировщик в дереве (src/core/jobs.h, tests/jobs_test.cpp, СВЕРКА LOAD-08 13.09); по ИСТ.КОДА это применение JOB-01. Ghoul2 заменяется MDL-05. ПРАВКА: «Стадия костей по сущностям в jobs (src/core/jobs.h): G2_TransformGhoulBones сейчас, скелет .dfo после MDL-05». Блокер: JOB-01 (без JOB-03).
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Распараллелить bone-стадию Ghoul2»
- БЛОКЕР 24.09: было «JOB-01,JOB-03», стало «JOB-01» — блокер закрыт (ревью 23.09)
- ПРЕДЛОЖЕНИЕ 24.09 (ПРИНЯТО владельцем 24.09), разбор в docs/DF3/DF3-Optimization-vs-Migration.md: СЖАТЬ — только скелет .dfo, не G2_TransformGhoulBones.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по решению владельца о миграции форматов, прежняя формулировка: «Стадия костей по сущностям в jobs (src/core/jobs.h): G2_TransformGhoulBones сейчас, скелет .dfo после MDL-05»
- РЕШЕНИЕ ВЛАДЕЛЬЦА 24.09 («все предложения принимаются»), разбор docs/DF3/DF3-Optimization-vs-Migration.md: сжата до .dfo.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S, снят закрытый блокер MDL-05 (df3Jobs уже поднят в tr_image_pipe.cpp, ~120 LOC на параллельный UpdatePose). GPU-скиннинг RB_SurfaceDfo вынесен в MDL-14.
- 16.12: Вынесен батч-диспетчер R_DfoPrepareEntityPoses + df3::dfo_jobs::DispatchPoseBatch (tr_dfo_pose_batch.h) поверх df3Jobs::Dispatch/Wait в R_AddEntitySurfaces (дедупликация инстансов, параллельный UpdateInstancePoseAtTime + PruneExpiredGore, inline-фоллбек при 0 воркерах или <2 инстансах). Покрыто тестом TestJob02ParallelPoseBatch в tests/dfo_runtime_test.cpp (red->green).
