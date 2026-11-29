---
id: "FIX-59"
title: "G2API_GetBoneAnimIndex писал по NULL, когда вызывающий не просил флаги и"
status: completed
effort: s
tags: ["fix", "движок"]
---

## Задача
G2API_GetBoneAnimIndex писал по NULL, когда вызывающий не просил флаги и скорость — падение стрельбы со свупа на t2_trip
- **Источник:** заход 23–24.09
- **Файл:** src/render/ghoul2/G2_API.cpp

## Заметки
- СДЕЛАНО 23.09, коммит 6e4a4b44. Подробности — в сообщении коммита и в DF-Shared-Bench-Time.md (раздел DF3) для строк стенда.
