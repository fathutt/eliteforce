---
id: "ARC-89"
title: "Музыка: `death_music` и имена роликов из кода в данные"
status: completed
effort: s
tags: ["arc", "архитектура"]
phase: "1 Фундамент"
completed_at: 2026-12-06
---

## Задача
Музыка: `death_music` и имена роликов из кода в данные
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #39

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #39: серьёзность желательно; зона звук; доказательство: `snd_music.cpp:547-554`, `cl_cin.cpp:2062-2106`; связано: ARC-83.
- 06.12 (4241cd96): death_music (snd_music.cpp), пути и правила роликов/титров (cl_cin.cpp) и тиры/миссии кампании JA (cl_rml.cpp) вынесены из платформенного кода в data/{ja,jo}/game.dfscript + campaign.dfscript; ратчет ARC-84 (check_game_names.py) снижен со 109 до 96 (snd_music.cpp, cl_cin.cpp, cl_rml.cpp — 0 хитов).
