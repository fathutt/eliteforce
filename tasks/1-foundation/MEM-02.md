---
id: "MEM-02"
title: "▼ Z_Malloc должен уважать параметр выравнивания"
status: pending
effort: s
tags: ["mem", "ядро"]
phase: "1 Фундамент"
dependencies: ["MEM-04"]
---

## Задача
▼ Z_Malloc должен уважать параметр выравнивания
- **§:** ф3
- **Источник:** роадмап §8.1
- **Эпик: разбор:** аллокаторы, UB
- **Блокер:** MEM-04

## Заметки
- Сейчас int /*unusedAlign*/ игнорируется при глобальном -msse2. Плюс убрать Sys_Sleep(1000) из аварийного пути
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/qcommon/z_memman_pc.cpp:279 `void *Z_Malloc(int iSize, memtag_t eTag, qboolean bZeroit, int /*unusedAlign*/)`; :302 `Sys_Sleep(1000); // sleep for a second, so Windows has a chance to shuffle mem to de-swiss-cheese it`; CMakeLists.txt:429-430 `set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -msse2")` / `-msse2` для CXX.
- 08.09 ПЕРЕОЦЕНКА — ПОНИЗИТЬ: Чинить выравнивание в том, что планируем убрать. Делать только если зона переживёт MEM-04.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Предмет жив (СВЕРКА 27.08), условие записано: делать только если зона переживёт MEM-04/MEM-01; пути только в заметке (теперь src/core/z_memman_pc.cpp).
