---
id: "VFS-04"
title: "Убрать S_ClearSoundBuffer из files.cpp и оформить FS_ReadBytes"
status: completed
effort: s
tags: ["vfs", "ядро"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Удалить 6 вызовов S_ClearSoundBuffer() из src/core/files.cpp и оформить единый потокобезопасный FS_ReadBytes поверх FS_FetchLocated + jobs.h
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/core/files.cpp, src/core/jobs.h

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «4. убираем ручные арены + PhysicsFS/io_uring»): срез 1/2 разбиения VFS-01.
- 18.12: Удалены все 6 вызовов S_ClearSoundBuffer() из src/core/files.cpp; FS_BuildOSPath/FS_LocateFile/FS_LooseMightHave сделаны потокобезопасными (thread_local, атомики, shared_mutex); добавлены FS_ReadBytes() и FS_ReadBytesBatch() поверх FS_FetchLocated + df3Jobs (коммит a7cc8a74).
