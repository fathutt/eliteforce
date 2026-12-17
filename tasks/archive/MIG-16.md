---
id: "MIG-16"
title: "Генераторы `mp_only.inc` (`gen_mponly.py`, `orphans.py`)"
status: cancelled
effort: s
tags: ["mig", "данные"]
phase: "m02-world-maps"
cancelled_at: 2026-12-17
---

## Задача
Генераторы `mp_only.inc` (`gen_mponly.py`, `orphans.py`) — в `tools/migrate`; проверка «второй прогон = 0 written»
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #14

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #14: серьёзность желательно; зона данные; доказательство: `mp_only.inc:1-12`; связано: AMG-01.
- 17.12 (СЛОВО ВЛАДЕЛЬЦА): снято, генераторы gen_mponly.py/orphans.py удалены, задача замещена AMG-06.
