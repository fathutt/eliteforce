---
id: "FRC-10"
title: "RPG-слой Этап 1: XP с trigger_secret/мини-боссов, in_combat-гейт и ветки Навыков в датападе"
status: pending
effort: m
tags: ["frc"]
phase: "m10-remaster-ja"
---

## Задача
Поверх закрытых FRC-01..04 расширить RmlUi-датапад до единого меню Skills (3 ветки: Световой меч / Сила / Выживание и Боевой фокус) с блокировкой пересборки в бою (in_combat) для JO и JA. Подвязать выдачу XP к trigger_secret, мини-боссам и целям миссий без респавна/гринда. Добавить поля rpg_state одним батчем (DF3_SAVE_FORMAT_VERSION +1) и покрыть арифметику XP / пола max() / in_combat-гейта C++ unit-тестами в tests/.
- **Источник:** screenplay-to-engine-tasks.md (17.12, P2 #8); DF-Shared-RPG-Layer.md
- **Файл:** src/game/common/sim/, src/ui/rml/, assets/rml/datapad.rml, tests/

## Заметки
- 17.12: Дельта поверх уже закрытых FRC-01..FRC-04 (пул SP, пол прокачки и force.rml уже в движке).
