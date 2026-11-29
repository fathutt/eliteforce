---
id: "OPS-06"
title: "Перевести реестр задач DF3 из DF3-Backlog.xlsx на taskmd в tasks/ внутри"
status: completed
effort: m
tags: ["ops", "процесс"]
phase: "8 Процесс"
completed_at: 2026-11-29
---

## Задача
Перевести реестр задач DF3 из DF3-Backlog.xlsx на taskmd в tasks/ внутри репозитория, адаптировать tools/registry/ от DF1/DF2, заморозить xlsx и подключить проект к общей веб-панели
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 29.11: «давай сначала переведем реестр на taskmd»
- **Файл:** tasks/, tools/registry/, .taskmd.yaml, tools/ci/local.sh, tools/ci/lane_map.py
- **Источник кода:** ours

## Заметки
- 29.11: переезд из DF3-Backlog.xlsx (1025 задач: 409 открытых по 9 папкам эпиков + 616 архив, 19 карточек влито); инструменты tools/registry/{taskfmt,taskops,xlsx_to_taskmd,test_taskops}.py + card_template.md + .taskmd.yaml
- 29.11: переезд реестра на taskmd завершён, commit cb0db392 (1026 задач: 409 открытых по 9 эпикам + 617 архив, 19 карточек влито, taskops --check + test_taskops + taskmd.exe validate + local.sh policy зелёные)
