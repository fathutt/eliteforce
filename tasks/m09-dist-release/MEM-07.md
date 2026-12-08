---
id: "MEM-07"
title: "Подключить глобальный override mimalloc при узком месте в MEM-04"
status: pending
effort: m
tags: ["mem", "ядро"]
phase: "m09-dist-release"
dependencies: ["MEM-04"]
---

## Задача
Условная задача: подключить глобальный override аллокатора mimalloc (MIT), только если замер профиля MEM-04 покажет аллокатор узким местом
- **Блокер:** MEM-04
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** CMakeLists.txt, third_party/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «4. убираем ручные арены + PhysicsFS/io_uring»): выделено из MEM-01; делать только по факту замера MEM-04.
