---
id: "VFS-01"
title: "Сделать тонкий ридер .dfpack (mmap/pread + Zstd в jobs.h)"
status: completed
effort: m
tags: ["vfs", "ядро"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Реализовать тонкий VFS-ридер общего формата .dfpack (DF-Shared-Formats.md §3: mmap/pread + Zstd-распаковка в воркерах jobs.h) поверх рыхлой data/, без PhysicsFS и io_uring/OVERLAPPED
- **§:** ф3
- **Источник:** роадмап §8.3
- **Источник кода:** ПРОВЕРЕНО 08.09: PhysicsFS (zlib) как слой архивов. Async-чтение поверх job system — наше
- **Эпик: разбор:** основа подсистемы: файловая система
- **Файл:** src/core/files.cpp, src/core/jobs.h

## Заметки
- Ноль вхождений aio_*/io_uring/OVERLAPPED/mmap. FS_ReadFile зовёт S_ClearSoundBuffer, чтобы звук не заикался - это диагноз
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: ноль вхождений aio_read / io_uring / OVERLAPPED / mmap( в code и shared (единственное совпадение — WS_OVERLAPPEDWINDOW в code/launcher/jkx_launcher_win32.cpp:464, к I/O не относится); code/qcommon/files.cpp:1807-1808 `// stop sounds from repeating` / `S_ClearSoundBuffer();` прямо в FS_ReadFile.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность низкая. ОСНОВАНИЕ: Асинхронного чтения по-прежнему нет по последней сверке (27.08), S_ClearSoundBuffer в FS_ReadFile; блокер JOB-01 фактически частично снят (пул есть, src/core/jobs.h) — проверить src/core/files.cpp.
- 30.11 (REG-CLEAN): JOB-01 закрыта; переключить зависимость на FMT-10.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «4. убираем ручные арены + PhysicsFS/io_uring»): сняты PhysicsFS и kernel async I/O; очистка S_ClearSoundBuffer и FS_ReadBytes вынесена в VFS-04 (S).
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): перед стартом VFS-01/02/PKG-01 трезво сравнить самописный .dfpack со стандартным .zip с 4096-выравниванием (zipalign: STORE для уже сжатых .ktx2/.ogg/.webm + компрессия для текста), который открывается Проводником/7-Zip/Python без самописного распаковщика и CLI-инспектора.
- 18.12: 736d6815 - вариант А (владелец): df3::ZipPack (mmap/MapViewOfFile + memory-backed, 4096-aligned STORE zero-copy slices, stateless thread-safe zlib DEFLATE) смонтирован в VFS наравне с .pk3; покрыт zip_pack_test (144/144 ctest PASS).
