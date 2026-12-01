---
id: "OPS-07"
title: "Дочистить tools/registry/ (CRLF, Windows stdout/replace/CLI/суб-ID) и"
status: pending
effort: s
tags: ["ops", "процесс"]
phase: "8 Процесс"
---

## Задача
Дочистить tools/registry/ (CRLF, Windows stdout/replace/CLI/суб-ID) и lane_map.py/lane_queue.py
- **Источник:** Аудит 29.11 (DF3-Audit-2026-11 / DF3-Backlog-Audit-2026-11)
- **Файл:** tools/registry/taskfmt.py, tools/registry/taskops.py, tools/ci/lane_map.py, tools/ci/lane_queue.py
- **Источник кода:** ours

## Заметки
- 30.11 (N12 / A2611-27): (1) taskfmt.py:123 нормализация CRLF, taskops.py Windows UTF-8 stdout, try/except при os.replace, CLI порядок флагов + with open, учет суб-литерных ID (MAP-01a) в NUM; (2) lane_map.py убрать tools/ci/ целиком из NO_LANE_PREFIXES (скрывает badbsp_*/win_cross.sh), добавить assets/materials/ и tools/migrate/, проверять rc _diff, поправить GROUPS[internallibs] в lane_queue.py и переснять lane_map.json на WSL ivan.
