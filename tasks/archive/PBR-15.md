---
id: "PBR-15"
title: "Wrapped diffuse: (NdotL + w) / (1 + w), параметром материала"
status: cancelled
effort: s
tags: ["pbr"]
---

## Задача
Wrapped diffuse: (NdotL + w) / (1 + w), параметром материала
- **Источник:** решение 19.08
- **Источник кода:** ДУБЛЬ PBR-11 08.09: обе строки — «Wrapped diffuse: (NdotL + w) / (1 + w)», текст совпадает дословно. Живёт PBR-11

## Заметки
- Даёт заворот света за терминатор без новых карт и без отдельного прохода. Это НЕ SSS, но 80% его читаемого эффекта

Перенесено 25.08 из docs/backlog/tasks.tsv, который был вторым реестром и удалён; там эта строка была PBR-11. Номер сменился: PBR-11 в xlsx уже занят другой задачей - это и была причина слияния.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: grep -i "wrap" по code/rd-vulkan/shaders/glsl/ даёт только две несвязанные строки про развёртку кубической карты теней (light_vert.tmpl:49 "atlas is a cube unwrapped into tiles", global.h:59 "Six faces of a cube, unwrapped three across and two"); ни wrapped diffuse, ни параметра материала под него нет.
