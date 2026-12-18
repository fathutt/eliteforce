---
id: "MEM-08"
title: "Перевести Z_Malloc на 64-битные размеры без вызова S_FreeOldestSound с рабочих"
status: completed
effort: m
tags: ["mem", "ядро"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Перевести Z_Malloc на 64-битные размеры без вызова S_FreeOldestSound с рабочих потоков при OOM и удалить мёртвый код src/core/ragl/
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** src/core/z_memman_pc.cpp; src/core/ragl/
- **Источник кода:** ours

## Заметки
- 18.12 (Аудит #3 P1): сейчас OOM внутри воркера df3Jobs может дернуть небезопасный S_FreeOldestSound на чужом потоке; src/core/ragl/ больше не используется и должен быть вычищен.
- 18.12: Z_Malloc/S_Malloc/Z_Size/Z_Free/Z_MemSize и zoneStats_t переведены на int64_t с защитой от переполнения; OOM-коллбеки (SND_FreeOldestSound, кэши CM/аудио/рендера) и Com_Error заблокированы на рабочих потоках (добавлены тесты в zone_mem_test + zone_mem_test_tsan PASS); мёртвый src/core/ragl/ полностью удалён.
