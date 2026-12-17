---
id: "MEM-01"
title: "Починить гонку и выравнивание в z_memman_pc.cpp, убрать Q3-костыли"
status: completed
effort: s
tags: ["mem", "ядро"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Убрать гонку в глобальном списке src/core/z_memman_pc.cpp (lock или снос списка), уважать alignment в Z_Malloc, удалить Sys_Sleep(1000), пустой Hunk_Alloc и мёртвые теги Ghoul2/MD3 (поглощает MEM-02)
- **§:** ф3
- **Источник:** роадмап §8.1
- **Источник кода:** ПЕРЕСМОТРЕНО 08.09 без оглядки на легаси: арены остаются нашими, но базовый аллокатор под ними — mimalloc (MIT), а не системный
- **Эпик: разбор:** аллокаторы
- **Файл:** src/core/z_memman_pc.cpp, src/core/tags.h

## Заметки
- Hunk_Alloc объявлен и нигде не определён; Z_TagFree - линейный проход по глобальному списку
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/qcommon/qcommon.h:721 `inline void *Hunk_Alloc( int size, qboolean bZeroIt = qtrue);` — определения нет нигде (есть только независимый R_Hunk_Alloc в рендерере); code/qcommon/z_memman_pc.cpp:703-711 `zoneHeader_t *pMemory = TheZone.Header.pNext; while (pMemory) { ... if ((eTag == TAG_ALL)
- (pMemory->eTag == eTag)) Zone_FreeBlock(pMemory); }` — линейный проход по глобальному списку.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность низкая. ОСНОВАНИЕ: Половина посылки — мёртвый код: Hunk_Alloc объявлен без определения и без вызовов (сказано в MEM-05: «исходная посылка описывала мёртвый код», потолок опущен 21.08); живая часть — Z_TagFree линейным проходом и переоценка 08.09 «убить зону» (MEM-04). Цель размыта между MEM-01 и MEM-05. ПРАВКА: открыто, блокер MEM-04; задача: «Заменить зону (src/core/z_memman_pc.cpp) аренами по областям жизни на mimalloc — по результатам замера MEM-04»; MEM-05 — её покадровый шаг; довод про Hunk_Alloc снять.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Арены с областями жизни: permanent / level / frame[2] + Pool<T>»
- БЛОКЕР 24.09: было «», стало «MEM-04» — ревью 23.09
- ПРЕДЛОЖЕНИЕ 24.09 (ПРИНЯТО владельцем 24.09), разбор в docs/DF3/DF3-Optimization-vs-Migration.md: СЖИМАЕТСЯ — новые загрузчики карты и .dfo сразу пишут в арену карты; остаток по MEM-04.
- РЕШЕНИЕ ВЛАДЕЛЬЦА 24.09 («все предложения принимаются»), разбор docs/DF3/DF3-Optimization-vs-Migration.md: сужается: новые загрузчики карты (FMT-03) и .dfo (MDL-05) сразу пишут в арену карты; объём остального — по MEM-04.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «4. убираем ручные арены + PhysicsFS/io_uring»): убраны ручные арены по всему движку; поглотила MEM-02; условный глобальный mimalloc вынесен в MEM-07 (только по результатам MEM-04).
- 17.12: Protected TheZone with std::recursive_mutex, honoured iAlign in Z_Malloc via pRawAlloc, removed Sys_Sleep(1000), dead Hunk_Alloc and 19 dead tags in tags.h, fixed Z_Free static-sentinel check; added zone_mem_test (+ TSan).
