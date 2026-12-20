---
id: "CIN-18"
title: "Dev-транспорт и раскадровка катсцен"
status: completed
tags: ["cin", "катсцены"]
completed_at: 2026-12-20
---

## Задача
Dev-транспорт и раскадровка катсцен: cin_pause, cin_step <ms>, cin_seek <ms>, cin_storyboard <prefix> <t1,t2,...>
- **Источник:** Штурм 20.12.2026 (агентский комбайн + DoF/квиксейвы)
- **Файл:** src/core/cin_storyboard.h; src/game/common/sim/g_main.cpp; src/game/common/sim/g_svcmds.cpp; src/game/common/script/game_script.{h,cpp}; tests/cin_storyboard_test.cpp
- **Источник кода:** ours

## Заметки
- 20.12: Добавлены dev-команды транспорта и раскадровки катсцен cin_pause, cin_step <ms>, cin_seek <ms> и cin_storyboard <prefix> <t1,t2,...> в sv_main.cpp/sv_ccmds.cpp + чистый планер src/core/cin_storyboard.h (автозахват PNG + dev_dump_frame + <prefix>_manifest.json, вне формата сейва). Покрыто cin_storyboard_test, гейт 8/8 PASS.
