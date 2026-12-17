---
id: "MAP-04"
title: "Добавить вкладку карты уровня в датапад RmlUi (зум, маркеры, fog)"
status: completed
effort: s
tags: ["map", "подача"]
phase: "m08-ui-video"
completed_at: 2026-12-18
---

## Задача
Добавить 5-ю вкладку карты уровня в датапад RmlUi (cl_rml.cpp, datapad.rml): векторная отрисовка через Draw2DGeometry, зум, маркеры игрока/целей и fog-of-war по кластерам
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/client/cl_rml.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «6. да»): UI-часть, выделенная из MAP-01 (ID MAP-04 во избежание коллизии с высотными MAP-01a/b/c).
- 18.12: 1a1b073e: added 5th datapad MAP tab with <levelmap> vector element (re.Draw2DGeometry batching, wheel/button zoom, drag pan, floor toggle, markers, PVS fog-of-war via CM_NumClusters); smokedatapad + level_map_test green.
