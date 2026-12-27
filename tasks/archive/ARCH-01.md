---
id: "ARCH-01"
title: "Граница код движка / данные и зачистка наследия JA/JO"
status: completed
effort: l
tags: ["arch", "архитектура-/-ci"]
phase: "m07-geo-pass"
completed_at: 2026-12-27
---

## Задача
Граница код движка / данные и зачистка наследия JA/JO: вынос игроспецифичных таблиц в campaign.dfscript (ef_campaign_config), HostEnv VFS/Cvar + gi.* в Ef2Server, исправление check_layering.py и check_game_names.py, офлайн-патчер EF1, возврат чанка LITS в EfStitchCmd, OpenAL EFX в sound/sound.txt и снос 141 несклеенной карты
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 26.12: 7-волновая доводка Elite Force Engine (ARCH-01, FX-01, PHY-01, снос 141 несклеенной карты)

## Заметки
- 27.12: Зачищено наследие JA/JO (rml/saber/loadout/kejim), ef_campaign_config.dfscript + Ef2Server HostEnv VFS/Cvar + gi.*, check_layering.py / check_game_names.py, офлайн-патчер EF1, чанк LITS в 20 сшитых .dfw, OpenAL EFX в data/ef{1,2}/sound/sound.txt и снос 141 несклеенной карты. Проверено: ef_asset_audit PASS, ef_walkthrough --mode stitched 20/20 (blank=0), ef_smoke PASS, 146/147 ctest.
