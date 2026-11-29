---
id: "MAP-3"
title: "Замер перехода между картами"
status: completed
effort: s
tags: ["map", "стенд"]
---

## Задача
Замер перехода между картами: куда уходят миллисекунды
- **Источник:** решено 23.08

## Заметки
- Без этого числа выбор между «предзагрузка в фоне плюс кросс-фейд» и «настоящая склейка через misc_bsp» - гадание. Разметить SV_SpawnServer по фазам (Hunk_Clear, CM_LoadMap, re.RegisterMedia_LevelLoadBegin, регистрация шейдеров и моделей, SV_InitGameProgs, спавн сущностей, первый кадр) и печатать таблицу в конце загрузки. Лейн: два перехода подряд на фикстурных картах, сумма фаз сходится с общим временем, и хотя бы одна фаза названа. Побочная польза - это же измерение нужно LDR-08

Перенесено 25.08 из docs/backlog/tasks.tsv, который был вторым реестром и удалён; там эта строка была MAP-3.
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Разметка по фазам и печать таблицы в конце загрузки уже сделаны и покрыты лейном (один отчёт на одну загрузку, каждая фаза требуется по имени, суммарное время ненулевое). Строка в бэклоге всё ещё открыта. ДОКАЗАТЕЛЬСТВО: code/server/sv_init.cpp:202-203 "Com_LoadPhaseBegin(); Com_LoadPhase( \"clearing the last level\" );", далее :294 "reading the collision tree", :318 "starting the gamecode and spawning entities", :322, :335; отчёт — code/qcommon/common.cpp:1665 "Com_Printf( \"load phase %5i ms %s\\n\", ... )" и :1671 "load total %5i ms, %i ms before the first phase"; лейн — tools/verify/smoke_headless.sh:8621 подсчёт "----- where the load went -----" против числа загрузок и :8646 "require \"load phase .* $phase\"" по каждому имени фазы.
