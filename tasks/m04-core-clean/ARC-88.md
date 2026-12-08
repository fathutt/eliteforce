---
id: "ARC-88"
title: "Вынести боевую логику Сил/сабель/урона из Q3_Interface в sim/"
status: pending
effort: m
tags: ["arc", "архитектура"]
phase: "m04-core-clean"
dependencies: ["ICA-09"]
---

## Задача
Вынести оставшиеся боевые обработчики SET_FORCE_*/SET_SABER*/SET_DAMAGEENTITY из Q3_Interface.cpp:8276-8806 в g_force/wp_saber/g_combat и убрать ui_prisonerobj_* (7 строк) в данные
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #30
- **Блокер:** ICA-09
- **Файл:** src/game/common/sim/Q3_Interface.cpp, src/game/common/sim/wp_saber.cpp

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #30: серьёзность важно; зона ICARUS/клиент; доказательство: `Q3_Interface.cpp:9161-9627`, `cl_ui.cpp:141` [П]; связано: ARC-84, 16.10.
- 30.11 (REG-CLEAN): добавить опечатку ui_prisonerobj_mintotal (cl_ui.cpp:142).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): урезано до M, блокер переведён с закрытой ARC-03 на ICA-09.
