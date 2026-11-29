---
id: "VFS-01"
title: "VFS поверх job system: async-чтение, декомпрессия в воркерах"
status: pending
effort: xl
tags: ["vfs", "ядро"]
dependencies: ["JOB-01"]
phase: "1 Фундамент"
---

## Задача
VFS поверх job system: async-чтение, декомпрессия в воркерах
- **§:** ф3
- **Блокер:** JOB-01
- **Источник:** роадмап §8.3
- **Источник кода:** ПРОВЕРЕНО 08.09: PhysicsFS (zlib) как слой архивов. Async-чтение поверх job system — наше
- **Эпик: разбор:** основа подсистемы: файловая система

## Заметки
- Ноль вхождений aio_*/io_uring/OVERLAPPED/mmap. FS_ReadFile зовёт S_ClearSoundBuffer, чтобы звук не заикался - это диагноз
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: ноль вхождений aio_read / io_uring / OVERLAPPED / mmap( в code и shared (единственное совпадение — WS_OVERLAPPEDWINDOW в code/launcher/jkx_launcher_win32.cpp:464, к I/O не относится); code/qcommon/files.cpp:1807-1808 `// stop sounds from repeating` / `S_ClearSoundBuffer();` прямо в FS_ReadFile.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность низкая. ОСНОВАНИЕ: Асинхронного чтения по-прежнему нет по последней сверке (27.08), S_ClearSoundBuffer в FS_ReadFile; блокер JOB-01 фактически частично снят (пул есть, src/core/jobs.h) — проверить src/core/files.cpp.
