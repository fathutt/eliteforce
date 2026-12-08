---
id: "ICA-12"
title: "Добавить мигратор .ibi -> .dfscript и прогнать все 2 376 скриптов"
status: pending
effort: m
tags: ["ica", "скрипты"]
phase: "m01-slice-d2"
dependencies: ["ICA-10"]
---

## Задача
Добавить конвертер .ibi -> .dfscript в df3migrate (по tools/verify/read_ibi.py) и офлайн-прогнать все 2 376 ретейловых .ibi JO/JA в data/ с 0 ошибок парсера и валидатора
- **Блокер:** ICA-10
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** tools/migrate/, data/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «7. бьем и расширяем»): срез 3/4 разбиения ICA-09 (ja 1 018 + jo 1 358 .ibi).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): закрыта ICA-07 — проверено через read_ibi.py: в ретейл JO scripts/yavin_swamp/force-weapons_y1.ibi блок 0 (SET_GRAVITY 800) стоит до AFFECT(kyle), это баг ретейл-скрипта Raven; валидатор мигратора должен учитывать эту особенность.
