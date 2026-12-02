---
id: "OPS-07"
title: "Дочистить tools/registry/ (CRLF, Windows stdout/replace/CLI/суб-ID) и"
status: completed
effort: s
tags: ["ops", "процесс"]
phase: "8 Процесс"
completed_at: 2026-12-02
---

## Задача
Дочистить tools/registry/ (CRLF, Windows stdout/replace/CLI/суб-ID) и lane_map.py/lane_queue.py
- **Источник:** Аудит 29.11 (DF3-Audit-2026-11 / DF3-Backlog-Audit-2026-11)
- **Файл:** tools/registry/taskfmt.py, tools/registry/taskops.py, tools/ci/lane_map.py, tools/ci/lane_queue.py
- **Источник кода:** ours

## Заметки
- 30.11 (N12 / A2611-27): (1) taskfmt.py:123 нормализация CRLF, taskops.py Windows UTF-8 stdout, try/except при os.replace, CLI порядок флагов + with open, учет суб-литерных ID (MAP-01a) в NUM; (2) lane_map.py убрать tools/ci/ целиком из NO_LANE_PREFIXES (скрывает badbsp_*/win_cross.sh), добавить assets/materials/ и tools/migrate/, проверять rc _diff, поправить GROUPS[internallibs] в lane_queue.py и переснять lane_map.json на WSL ivan.
- 02.12: taskfmt.py CRLF->LF, taskops.py суб-литерные ID в NUM / UTF-8 stdout / try-except os.replace / произвольный порядок CLI-флагов (+3 регрессионных теста в test_taskops.py, 0 failures); lane_map.py убран blanket tools/ci/ (badbsp_->badbsp, win_cross.sh->windows, tools/migrate/->no-lane, assets/materials/ в _repo_rel, проверка rc _diff) + per-stage GCOV_PREFIX для GROUPS в lane_queue.py. Commit f55e4307 (пересъёмка полного lane_map.json требует полного sweep — ждёт слова владельца).
