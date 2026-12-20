---
id: "AMG-12"
title: "Переделка пролога JA (JA-11): Raven's Claw в yavin1, соло-джунгли в yavin1b, academy1"
status: completed
effort: m
tags: ["amg"]
phase: "m10-remaster-ja"
completed_at: 2026-12-20
---

## Задача
В yavin1 убрать одноразовый Yavin Runner II, пилота и толпу студентов; посадить в Raven's Claw Кайла, Джейдена и Роша, переназначив 01PIL001-006 на Кайла. В yavin1b убрать обломки шаттла на спавне (оставить далёкий дым за гребнем), вырезать эскорт-AI Роша и 17 реплик (01ROP008-022, 01JAK005-006), добавить визуальный ориентир на ствол над оврагом. В academy1 переписать 01LUK011/013, 01ROP027, 01KYK007-009 (ремонт Когтя до Мостика 19).
- **Источник:** screenplay-to-engine-tasks.md (17.12, P1 #6)
- **Файл:** data/ja/scripts/ (yavin1, yavin1b, academy1), data/ja/text/en/

## Заметки
- 20.12: JA-11 пролог переделан — в yavin1 Yavin Runner II заменён на ravensclaw.md3, shuttlepilot на NPC_Kyle, удалены 9 безымянных студентов и 4 мёртвых скрипта; в yavin1b вырезаны 8 мешей и 1488 брашей разбитого шаттла, удалён эскорт-AI Роша (13 сущностей, 8 скриптов, 17 реплик 01ROP008..022/01JAK005), door_lever/pre_rosh_puzzle и pregetdown переведены в соло-режим; в academy1 и data/ja/text/en/*.def применены все 84 переписанных ключа JA_Retail_Rewrite_Manifest.tsv.
