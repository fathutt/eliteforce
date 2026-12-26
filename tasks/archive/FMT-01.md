---
id: "FMT-01"
title: "Перевести весь контент EF2+EF1 в .dfscript"
status: completed
effort: xl
tags: ["fmt", "форматы"]
phase: "m08-light-release"
completed_at: 2026-12-26
---

## Задача
Перевести весь контент EF2+EF1 в .dfscript (вкл. .scr, .st, .ai, .cam, .kfc, .cin, .snd, .mus, .gdb, .gpf, .txt, campaign), .def и .ktx2; вычистить data/
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 26.12: полный перевод контента EF1/EF2 в форматы DF3, выход на ретейл-фри и склейка всех 19 локаций/хабов в Blender

## Заметки
- 26.12: все форматы EF2 и EF1 (.scr/.st/.ai/.cam/.kfc/.cin/.snd/.mus/.gdb/.gpf/.txt/game.cfg -> .dfscript; .loc/.dlg/.blg -> text/en/*.def; campaign.dfscript; 9186 текстур в BC7/BC5/RGBA8 .ktx2; удалены .urc/.cfg/.webm), обновлены парсеры ef2_fgame/ef2_cgame/ef2_server и ef_asset_audit.py. Проверено: ctest 145/145, ef2_server_test, ef_walkthrough 141/141, ef_smoke (ktx2 direct), ef_asset_audit PASS.
