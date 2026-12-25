---
id: "FGAME-02"
title: "M3.3: перевести src/engine/api/ и src/server/ напрямую на ef2_fgame"
status: completed
effort: xl
tags: ["fgame", "движок"]
phase: "m03-fgame-ef2"
completed_at: 2026-12-25
---

## Задача
M3.3: перевести src/engine/api/ и src/server/ напрямую на ef2_fgame (~140 gi.* вызовов), вычистить JA/JO-геймкод (src/game/common/, saber/force/ICARUS) и обновить CI-гейты
- **Источник:** SCOPE.md / PORT_NOTES.md (СЛОВО ВЛАДЕЛЬЦА 25.12)

## Заметки
- 25.12: ef2_fgame переведён в SHARED (libef2_fgame.so экспортирует ровно 1 символ GetGameAPI) + изолированный ef2_server_host; прямой серверный мост src/server/sv_ef2_engine.cpp и нативный клиент src/game/ef2_cgame/cg_main.cpp; добавлены games/{ef2,ef1}/game.dfscript; удалены src/game/common/ (~230 файлов JO/JA), старый src/server/sv_*.cpp, force_floor/force_side, 10 устаревших JO/JA CI-гейтов и 19 JO/JA-тестов (script_vm перенесён в src/core/). Сборка df3.x86_64 + df3migrate + 139/139 ctest (1.56s) + живой запуск df3.x86_64 --null-gpu на m1l1a-borg_sphere (2072 ents, exit 0).
