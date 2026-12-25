---
id: "FGAME-03"
title: "M3.3: подключить cm_dfw коллизии, .dfnav"
status: completed
effort: l
tags: ["fgame", "навигация"]
phase: "m03-fgame-ef2"
completed_at: 2026-12-25
---

## Задача
M3.3: подключить cm_dfw коллизии, .dfnav (Recast/Detour вместо PathFinder в navigate.cpp), area-порталы и versioned saves; добиться живого прогона m1l1a-borg_sphere
- **Источник:** SCOPE.md / PORT_NOTES.md (СЛОВО ВЛАДЕЛЬЦА 25.12)

## Заметки
- 25.12: ef2_world_col (.dfw brush/ColMesh BVH + area portals + .dfnav Recast/Detour) + ef2_server (~140 gi.* + AliasList_t mirror + global/game.cfg) + FollowNodePath .dfnav hook (gi.Nav_FindPath) + Archiver::ArchiveSafePointer x64 sizeof(&index) fix + df3migrate ef2-runtime/.dfnav. Живой прогон m1l1a-borg_sphere: 2072 spawned, 546 active ents, 69 DFO models, 200 ticks + WriteLevel/ReadLevel + 50 post-load ticks (ef2_server_test OK).
