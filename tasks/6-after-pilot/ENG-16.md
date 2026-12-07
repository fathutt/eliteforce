---
id: "ENG-16"
title: "Вычистить MP-флаги cvar, потолки Q3-ресурсов и legacy-код files.cpp"
status: pending
effort: m
tags: ["eng"]
phase: "1 Фундамент"
---

## Задача
Вычистить MP-флаги cvar, потолки Q3-ресурсов и legacy-код files.cpp
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/core/{cvar,files}.cpp, src/core/{q_shared,game_limits,qcommon}.h
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): убрать MP-флаги CVAR_USERINFO/SERVERINFO/SYSTEMINFO и линейный cvar_indexes[8192], снять потолки MAX_MODELS=256/MAX_SOUNDS=380/MAX_FX=128/MAX_FILE_HANDLES=64, вычистить fs_cdpath/fs_copyfiles/FS_GetModList/FS_IsDemoExt после перехода на .dfpack.
