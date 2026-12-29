---
id: "STITCH-01"
title: "Настоящая сшивка сюжетных эпизодов (тяжёлая волна)"
status: completed
effort: xl
tags: ["stitch", "геометрия-/-сшивка"]
phase: "m07-geo-pass"
completed_at: 2026-12-29
---

## Задача
Настоящая сшивка сюжетных эпизодов (тяжёлая волна): фикс двойного сдвига origin-brush бмоделей в ef_stitch.cpp, полный мердж скриптов и музыки секций 1..N с ремаппингом s<k>_, сдвиг координат всех .kfc/.cam/.cin, ленивая активация/изоляция секций и честная связность переходов
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «1. выкидываем»; «2. делаем отдельную тяжелую волну по настоящей сшивке. единый масштаб берем. возвращаем, геймплей трогаем, запрет сними. во втрой игре враги тоже не шевелятся). агрессивно переводим все катсцены на наш режиссер - все равно будем переделывать их все. эффекты точно заменяем»; «hud ставить только в правую часть экрана и подавать, как данные с визора + хроматические аберрации»

## Заметки
- 29.12: Fixed origin-brush bmodel double shift via unshiftedPlaneMap, merged sections 1..N Morpheus scripts/music with global allowlist & s<k>_ rewriting, shifted .cam/.kfc/.cin without double-shifting, added lazy section activation/dormancy, and rebuilt all 20 worlds
