---
id: "RET-01"
title: "Выход на 100% ретейл-фри: выпилить .pk3/fs_cdpath, выгрузить level/src/"
status: completed
effort: m
tags: ["ret", "ретейл-фри"]
phase: "m08-light-release"
completed_at: 2026-12-26
---

## Задача
Выход на 100% ретейл-фри: выпилить .pk3/fs_cdpath, выгрузить level/src/, вычистить JO/JA хвосты и перевести smoke_retailfree.sh на EF1+EF2
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 26.12: полный перевод контента EF1/EF2 в форматы DF3, выход на ретейл-фри и склейка всех 19 локаций/хабов в Blender

## Заметки
- 26.12: выпилен .pk3-маунт и FS_LoadZipFile из src/core/files.cpp (VFS монтирует только 4096-aligned .zip), переведён tools/blender_bridge.py на пути проекта EF (/mnt/f/eliteforce/temp/blender_work, --game ef2, stdin=DEVNULL), обновлён tools/verify/smoke_retailfree.sh под live EF2+EF1 (0 .pk3, 0 legacy-форматов, save/load, OpenAL, Vulkan ktx2 direct + 0 leaks). Проверено: ctest 145/145, smoke_retailfree null_gpu=1 и null_gpu=0 PASS.
