---
id: "ARC-95"
title: "Убрать BSP-хвост worldSector_t и CM_LeafCluster из sv_world.cpp"
status: completed
effort: s
tags: ["arc", "архитектура"]
phase: "m02-world-maps"
completed_at: 2026-12-16
---

## Задача
Убрать ретейловый BSP-хвост (worldSector_t, CM_LeafCluster) из src/server/sv_world.cpp поверх нативного BVH-мира WLD-07
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/server/sv_world.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): выделено при разбиении ARC-93.
- 16.12: replaced worldSector_t with 3D dynamic SvEntityBvh (sv_entity_bvh.h + sv_entity_bvh_test) and replaced CM_PointLeafnum/CM_BoxLeafnums/CM_LeafArea/CM_LeafCluster with native CM_PointAreaCluster/CM_BoxAreaClusters over DfwClipWorld areaBvh.
