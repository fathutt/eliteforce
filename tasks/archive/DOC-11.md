---
id: "DOC-11"
title: "8 файлов `src` с «or any later version» (`json.h`, `al_sound.cpp`…)"
status: completed
effort: xs
tags: ["doc", "лицензия"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
8 файлов `src` с «or any later version» (`json.h`, `al_sound.cpp`…) — сверить происхождение
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #38

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #38: серьёзность желательно; зона лицензия; доказательство: grep = 8; связано: LIC-01.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): сжато до XS (проверить происхождение al_sound.cpp/json.h и задокументировать 8 upstream GPLv2+ файлов в CREDITS.md, заголовки не трогать).
- 18.12: Проверены upstream GPLv2+ файлы в src/: al_sound.cpp уже переписан как GPLv2-only, в дереве ровно 5 verbatim GPLv2+ файлов (md4.cpp, con_passive.cpp, con_tty.cpp, json.h, tr_shader.cpp); оформлен CREDITS.md с происхождением и таблицами зависимостей (коммит 517e3e04).
