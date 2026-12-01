---
id: "ARC-88"
title: "Механики сил/сабель/урона из `Q3_Set*`"
status: pending
effort: l
tags: ["arc", "архитектура"]
phase: "1 Фундамент"
dependencies: ["ARC-03"]
---

## Задача
Механики сил/сабель/урона из `Q3_Set*` — в API платформы; `ui_prisonerobj_*` — из движка и игры в данные
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #30
- **Блокер:** ARC-03

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #30: серьёзность важно; зона ICARUS/клиент; доказательство: `Q3_Interface.cpp:9161-9627`, `cl_ui.cpp:141` [П]; связано: ARC-84, 16.10.
- 30.11 (REG-CLEAN): добавить опечатку ui_prisonerobj_mintotal (cl_ui.cpp:142).
