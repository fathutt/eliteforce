---
id: "ENG-15"
title: "Снести устаревший StringEd (.sp/.str) после перехода на text/<lang>/*.def"
status: pending
effort: s
tags: ["eng"]
phase: "3 Данные"
---

## Задача
Снести устаревший StringEd (.sp/.str) после перехода на text/<lang>/*.def
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/core/stringed_ingame.cpp, src/core/stringed_sp.cpp
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#5). Убрать 1588-строчный загрузчик ретейловых .sp/.str и #ifdef _STRINGED после PIL-03, оставив единый слой FMT-11 (text/<lang>/*.def).
