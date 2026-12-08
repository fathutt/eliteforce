---
id: "ARC-95"
title: "Убрать BSP-хвост worldSector_t и CM_LeafCluster из sv_world.cpp"
status: pending
effort: s
tags: ["arc", "архитектура"]
phase: "m02-world-maps"
dependencies: ["WLD-07"]
---

## Задача
Убрать ретейловый BSP-хвост (worldSector_t, CM_LeafCluster) из src/server/sv_world.cpp поверх нативного BVH-мира WLD-07
- **Блокер:** WLD-07
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/server/sv_world.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): выделено при разбиении ARC-93.
