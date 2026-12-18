---
id: "AUD-09"
title: "Пайплайн подгрузки переозвученных и новых реплик JO (44+32) и JA (182+84) с .def/.lip/UI-08"
status: completed
effort: m
tags: ["aud"]
phase: "m10-remaster-ja"
completed_at: 2026-12-18
---

## Задача
Реализовать пайплайн импорта и валидации новых и переозвученных реплик по TSV-манифестам JO (44 новых + 32 ретейл-перезаписи) и JA (182 новых + 84 ретейл-перезаписи) с точными ключами .def, .lip и субтитрами UI-08, а также синхронизацию с пошотовой OT-режиссурой (CAM-01/03/04 + camera_dof) совместно с /home/ivan/df3-art.
- **Источник:** screenplay-to-engine-tasks.md (17.12, P3 #12)
- **Файл:** tools/, data/{jo,ja}/{text,sound}/

## Заметки
- 18.12: добавлен CLI-пайплайн tools/lipsync/voice_pipeline.py (validate / sync-def с FMT-21 санитизацией кавычек / build-lipsync -> .dfls). Проверено строго на живых TSV: JO 44+32 (32/32 ключей в .def, 0 errors), JA 182+84 (84/84 ключей в .def, 0 errors); селфтест в CI stage_tests.
