---
id: "FMT-21"
title: "Починить 7 обрезанных строк .def (JO/JA) и добавить unit-тест парных кавычек"
status: completed
effort: s
tags: ["fmt"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Починить 7 обрезанных строк .def (баг старого экспортёра .sp -> .def на внутренних кавычках): 6 ключей в data/jo/text/en/*.def (JO_Module_Patch_Manifest.yaml -> def_truncation_fixes) и 02KYK015 в data/ja/text/en/yavin2.def (JA_Module_Patch_Manifest.yaml). Покрыть валидатор .def быстрым C++ unit-тестом на парные кавычки в tests/ (увидеть красным до правки).
- **Источник:** screenplay-to-engine-tasks.md (17.12, P0 #1)
- **Файл:** data/jo/text/en/*.def, data/ja/text/en/yavin2.def, tests/text_def_test.cpp

## Заметки
- 18.12: Починены 7 обрезанных строк .def (6 в data/jo/text/en/*.def + 02KYK015 в data/ja/text/en/yavin2.def, бэкап в temp/df3/backup/fmt21-defs/), исправлен ExtractQuotedOrWord в tools/migrate/text_def.cpp, добавлен df3text::HasPairedQuotes и тест в text_def_test.cpp (увиден красным 7/6162 до правки, зелёным 6162/6162 после; коммит a7cc8a74).
