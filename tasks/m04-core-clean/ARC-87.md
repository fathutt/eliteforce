---
id: "ARC-87"
title: "«Игрок между уровнями» из движка в игру (чанк через `sg_export`)"
status: pending
effort: m
tags: ["arc", "архитектура"]
phase: "m04-core-clean"
---

## Задача
«Игрок между уровнями» из движка в игру (чанк через `sg_export`)
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #11
- **Файл:** src/server/sv_ccmds.cpp; src/server/sv_savegame.cpp; src/game/common/sim/g_client.cpp; src/game/ja/sim/g_client_ja.cpp; src/game/jo/sim/g_client_jo.cpp

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #11: серьёзность важно; зона сервер; доказательство: `sv_ccmds.cpp:96-260`, `sv_savegame.cpp:393-515`; связано: ARC-83.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): снят закрытый блокер ARC-03; забирает на себя playersave/playerammo/playerinv/playerfplvl из ARC-92, снимает крупную ветку Com_IsOutcast() в src/server/ (помогает ARC-83).
