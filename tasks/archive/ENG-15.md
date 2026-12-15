---
id: "ENG-15"
title: "Снести устаревший StringEd (.sp/.str) после перехода на text/<lang>/*.def"
status: completed
effort: s
tags: ["eng"]
phase: "m02-world-maps"
completed_at: 2026-12-15
---

## Задача
Снести устаревший StringEd (.sp/.str) после перехода на text/<lang>/*.def
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/core/stringed_ingame.cpp, src/core/stringed_sp.cpp
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#5). Убрать 1588-строчный загрузчик ретейловых .sp/.str и #ifdef _STRINGED после PIL-03, оставив единый слой FMT-11 (text/<lang>/*.def).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): проставлен блокер PIL-03 (ожидает полный переход на text/<lang>/*.def).
- 15.12 (7317b9bb): stringed_ingame.{cpp,h} переписан только под нативные text/<lang>/*.def; удалены stringed_sp.cpp, sp_parse.h, stringed_interface.{cpp,h}, strip_objectives.h, sp_parse_test.cpp и 6 .sp/.str фикстур; датапад JO переведён на objectiveTable + objectives.def.
