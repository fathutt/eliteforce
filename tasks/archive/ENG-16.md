---
id: "ENG-16"
title: "Вычистить MP-флаги cvar, потолки Q3-ресурсов и legacy-код files.cpp"
status: completed
effort: m
tags: ["eng"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Вычистить MP-флаги cvar, потолки Q3-ресурсов и legacy-код files.cpp
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/core/{cvar,files}.cpp, src/core/{q_shared,game_limits,qcommon}.h
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): убрать MP-флаги CVAR_USERINFO/SERVERINFO/SYSTEMINFO и линейный cvar_indexes[8192], снять потолки MAX_MODELS=256/MAX_SOUNDS=380/MAX_FX=128/MAX_FILE_HANDLES=64, вычистить fs_cdpath/fs_copyfiles/FS_GetModList/FS_IsDemoExt после перехода на .dfpack.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): подтверждена M, проставлены реальные зависимости ENG-10 (CS_*INFO) и VFS-01 (fs_cdpath нужен до .dfpack), дедуп с ENG-11; сдвиг MAX_MODELS/SOUNDS/FX бампает сейв.
- 15.12 (7317b9bb): fs_cdpath и fs_copyfiles уже выпилены из files.cpp/sys_main.cpp; остались MP-флаги cvar, потолки MAX_MODELS/SOUNDS/FX/FILE_HANDLES и FS_GetModList/FS_IsDemoExt.
- 18.12: 736d6815 - убраны MP-флаги cvar (CVAR_USERINFO/SERVERINFO/SYSTEMINFO), Cvar_InfoString*, sets/setu, FS_GetModList/FS_IsDemoExt; cvar_indexes[8192] заменён на std::deque пул, fsh[MAX_FILE_HANDLES] на динамический вектор; DF3_MAX_MODELS=2048, DF3_MAX_SOUNDS=2048, DF3_MAX_FX=1024; сейв v44 сохранён (name -> CVAR_SAVEGAME).
