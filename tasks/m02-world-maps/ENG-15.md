---
id: "ENG-15"
title: "Снести устаревший StringEd (.sp/.str) после перехода на text/<lang>/*.def"
status: pending
effort: s
tags: ["eng"]
phase: "m02-world-maps"
dependencies: ["PIL-03"]
---

## Задача
Снести устаревший StringEd (.sp/.str) после перехода на text/<lang>/*.def
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/core/stringed_ingame.cpp, src/core/stringed_sp.cpp
- **Источник кода:** ours
- **Блокер:** PIL-03

## Заметки
- 07.12: ревью ретейл-якорей (#5). Убрать 1588-строчный загрузчик ретейловых .sp/.str и #ifdef _STRINGED после PIL-03, оставив единый слой FMT-11 (text/<lang>/*.def).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): проставлен блокер PIL-03 (ожидает полный переход на text/<lang>/*.def).
