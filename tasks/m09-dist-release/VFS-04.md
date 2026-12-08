---
id: "VFS-04"
title: "Убрать S_ClearSoundBuffer из files.cpp и оформить FS_ReadBytes"
status: pending
effort: s
tags: ["vfs", "ядро"]
phase: "m09-dist-release"
---

## Задача
Удалить 6 вызовов S_ClearSoundBuffer() из src/core/files.cpp и оформить единый потокобезопасный FS_ReadBytes поверх FS_FetchLocated + jobs.h
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/core/files.cpp, src/core/jobs.h

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «4. убираем ручные арены + PhysicsFS/io_uring»): срез 1/2 разбиения VFS-01.
