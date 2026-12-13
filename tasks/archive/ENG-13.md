---
id: "ENG-13"
title: "Перевести src/game/common/ и сейв на int64 мкс, снять мост MS_COMPAT"
status: completed
effort: m
tags: ["eng", "ядро"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Перевести таймеры/level.time/cg.time в src/game/common/ и формат сейва (DF3_SAVE_FORMAT_VERSION +1) на int64_t микросекунды, снять временный мост ENG-17 и перезаписать ленты повторов
- **Источник:** Слово владельца 28.10 (TIME-01)
- **Пачка/находка:** TIME-01 28.10

## Заметки
- СЛОВО ВЛАДЕЛЬЦА 28.10: «моддер не получит, но я хочу единообразия :)»; «да, запиши. и все пункты по языку принимаю» — TIME-01 (свод DF-Shared-Principles.md): в тексте секунды дробным числом, внутри движков — целые микросекунды int64 (часы, таймеры, ожидания, сейвы, ленты). Для DF3 мс → мкс точно (×1000). Отдельная задача, после этапа 1 dfscript. Меняет формат сейва (версия +1) и ленты (перезапись), DET-03.
- 01.12: записка DF2 from-df2-01-12.md — ориентир по переводу на int64_t мкс: DF2 ENG-58 (5d33571b..825ab374, 0 сдвига эталонов до окна переформатирования).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): разбито на ENG-17 (M, ядро+MS_COMPAT) -> ENG-13 (M, game+сейв).
- 13.12: переведены src/game/common/, cgame, FX, G2API/.dfo, G_Timer (TDTA int64_t), playerStateFields/usercmd и сейв (DF3_SAVE_FORMAT_VERSION=33) на int64_t мкс; перед снятием моста DF3_VERIFY_MS_COMPAT=1 подтверждено 28/28 JA и 28/28 JO совпадение player+entities CRC с базой 34fc8b23 (пойман и поправлен fallback <=0 dt в PmoveSingle -> 1 мс); снят временный мост MS_COMPAT; san+release 0 новых warning, san ctest 73/73 PASS, 23-ступенчатый гейт PASS, commit a092747c
