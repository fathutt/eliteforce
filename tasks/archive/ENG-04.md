---
id: "ENG-04"
title: "hoth2 с /opt/retail/ja: r_lightmap 0→1 на лету и затем vid_restart"
status: completed
effort: s
tags: ["eng", "движок"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
hoth2 с /opt/retail/ja: r_lightmap 0→1 на лету и затем vid_restart — нет segfault; чисто — закрыть вместе с FIX-13
- **Источник:** находка 28.08
- **Файл:** code/rd-vulkan/tr_shader.cpp, code/rd-vulkan/vk_init.cpp
- **Эпик: разбор:** segfault при vid_restart

## Заметки
- НАЙДЕНО 28.08 при разборе синевы на hoth2. Последовательность: загрузить hoth2 с ретейла, set r_fullbright 1, vid_restart (проходит), set r_fullbright 0, set r_lightmap 1, vid_restart - Segmentation fault, exit 139. Скриншоты до падения сохранены, то есть первый vid_restart отработал полностью. Подозрение на пересборку материалов при r_lightmap: этот режим меняет, какая стадия считается осветительной, и делает это на уже загруженном мире. Проверять с валидацией слоёв и под отладчиком. Отдельно проверить, не тот же ли это корень, что у двух segfault на прогоне ретейл-карт (ENG-02).
- СВЕРКА 13.09 по дереву 0c8fbe0: ЧАСТИЧНО. Латч с r_lightmap снят, vid_restart для него больше не нужен: tr_init.cpp:1633 { &r_lightmap, "r_lightmap", "0", CVAR_ARCHIVE_ND — то есть последовательность из строки воспроизвести уже нельзя. Сам segfault на ретейле у нас непроверяем: ретейл-карт в дереве нет (retail_maps.sh:65 — список имён, не данные).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Последовательность из строки невоспроизводима (латч с r_lightmap снят, tr_init.cpp:1633), а «ретейл у нас непроверяем» неверно — ретейл лежит на стенде /opt/retail/ja; от строки зависит откат трассировки FIX-13; пути code/ старые. ПРАВКА: открыто; задача: «hoth2 с /opt/retail/ja: r_lightmap 0→1 на лету и затем vid_restart — нет segfault; чисто — закрыть вместе с FIX-13».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «vid_restart с r_lightmap 1 на ретейл-карте - segfault»
- 03.12 (loud-1): живой прогон hoth2 с /opt/retail/ja под san (ASan/UBSan) + lavapipe + VK_LAYER_KHRONOS_validation (r_fullbright 1 -> vid_restart -> r_lightmap 1 -> vid_restart -> r_lightmap 0 -> vid_restart); попутно пойман и починен UBSan memcpy(buffer, nullptr, 0) в SerializeGhoul2Info (src/render/ghoul2/G2_API.cpp:259-277); повторный прогон чисто rc=0, 0 segfault, 0 ошибок валидации, commit 9b257bbc.
