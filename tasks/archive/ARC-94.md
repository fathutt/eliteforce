---
id: "ARC-94"
title: "Заменить gsl::span (178 мест) на std::span и вывести gsl-lite"
status: completed
effort: s
tags: ["arc", "архитектура"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Заменить все 178 вхождений gsl::span на стандартный C++20 std::span и удалить зависимость gsl-lite
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/, CMakeLists.txt

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): выделено при разбиении ARC-19.
- 17.12: Replaced gsl::cstring_span/gsl::span/gsl::czstring with C++20 std::span<const char>/const char*, deleted src/core/safe/gsl.h and third_party/gsl-lite, removed GSLIncludeDirectory from CMake.
