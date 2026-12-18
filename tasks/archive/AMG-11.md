---
id: "AMG-11"
title: "Линейная 3-актная кампания JA в campaign.dfscript (JA-01, JA-10)"
status: completed
effort: m
tags: ["amg"]
phase: "m10-remaster-ja"
completed_at: 2026-12-18
---

## Задача
Отключить экраны выбора миссий тиров (tier1/tier2/tier3) и текстовые поп-апы брифингов; выстроить фиксированную 3-актную последовательность (43 сцены, 40 мостиков, 7 возвратов в Академию, 7 склеенных планет). Убрать Бобу Фетта из t3_bounty (замена на радио-ветку полковника Браска 24BRK050-052). Выбор клинком в taspir2 (Сцена 40) без UI-окна: удар по Рошу = Dark, выключение меча WP_NONE = Light.
- **Источник:** screenplay-to-engine-tasks.md (17.12, P1 #5)
- **Файл:** games/ja/campaign.dfscript, data/ja/scripts/ (t3_bounty, taspir2)

## Заметки
- 18.12: линейная 3-актная кампания JA в games/ja/campaign.dfscript и src/core/campaign.{h,cpp} (39 шагов, повторные возвраты в academy1/academy6, автопропуск optional-карт, отключение экранов тиров и брифингов в G_ChangeMap/cl_rml.cpp); Боба Фетт удалён из t3_bounty с заменой на радио полковника Браска (24BRK050..052); выбор в taspir2 переведён на бесконечный выбор клинком без UI-окна.
