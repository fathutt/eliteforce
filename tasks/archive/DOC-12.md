---
id: "DOC-12"
title: "Синхронизировать устаревшие спеки"
status: completed
effort: s
tags: ["doc", "документация"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Синхронизировать устаревшие спеки (DF3-Map-Format.md, DF3-Game-Description-Keys.md, DF-Shared-Formats.md) с текущим кодом движка и закрыть хвост WLD-09 по внутрипланетным переходам JA
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** /mnt/f/df_remake/docs/DF3/; /mnt/f/df_remake/docs/SHARED/; data/ja/
- **Источник кода:** ours

## Заметки
- 18.12 (Аудиты #1/#2 P2): в спеках остались устаревшие поля форматов и отсутствуют новые ключи кампании/RPG; также проверить внутрипланетные склейки JA после пересборки кампании.
- 18.12: синхронизированы DF3-Map-Format.md (.dfw v2.0, LITS/IBLP/INST/ROOF, типизированный ENTS, удаление PORT/patches.src/.bsp fallback, актуальный df3convert/df3bake), DF3-Game-Description-Keys.md (эффекты на .dfscript, ammo, линейная кампания JA, тиры 1..3; check_game_keys 252/252), DF-Shared-Formats.md (Vorbis-only, 4096-выровненный .zip DF3, .dfm v2, .dfnav/.dfmap/.dfls, .dfw v2.0, .dfo MRPH), а также DF-Shared-AV-Spec.md (OpenAL+EFX в DF3) и DF-Shared-Replay.md (DF3R v3); хвост WLD-09 по внутрипланетным переходам JA перенесён в AMG-07.
