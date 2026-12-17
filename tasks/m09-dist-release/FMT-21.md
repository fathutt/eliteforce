---
id: "FMT-21"
title: "Починить 7 обрезанных строк .def (JO/JA) и добавить unit-тест парных кавычек"
status: pending
effort: s
tags: ["fmt"]
phase: "m09-dist-release"
---

## Задача
Починить 7 обрезанных строк .def (баг старого экспортёра .sp -> .def на внутренних кавычках): 6 ключей в data/jo/text/en/*.def (JO_Module_Patch_Manifest.yaml -> def_truncation_fixes) и 02KYK015 в data/ja/text/en/yavin2.def (JA_Module_Patch_Manifest.yaml). Покрыть валидатор .def быстрым C++ unit-тестом на парные кавычки в tests/ (увидеть красным до правки).
- **Источник:** screenplay-to-engine-tasks.md (17.12, P0 #1)
- **Файл:** data/jo/text/en/*.def, data/ja/text/en/yavin2.def, tests/text_def_test.cpp
