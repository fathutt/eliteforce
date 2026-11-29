---
id: "FIX-63"
title: "Консольная «spawn <предмет>» роняет уровень"
status: completed
effort: s
tags: ["fix", "игра"]
completed_at: 2026-09-24
---

## Задача
Консольная «spawn <предмет>» роняет уровень: BG_CanItemBeGrabbed: index out of range (G_FindLookItem видит недоделанный предмет)
- **Источник:** находка 24.09 (FIX-62)
- **Файл:** src/game/{ja,jo}/game/g_active.cpp
- **Пачка/находка:** 362da8bc

## Заметки
- 24.09, коммит 362da8bc. НАЙДЕНО при проверке FIX-62: «spawn ammo_thermal» с консоли ронял уровень ERR_DROP «BG_CanItemBeGrabbed: index out of range». G_SpawnItem ставит ->item, а ET_ITEM и s.modelindex ставит FinishSpawningItem через несколько кадров; предметы карты до этого не прилинкованы, а UserSpawn линкует сущность до вызова spawn-функции — G_FindLookItem (поиск предмета под взглядом, коробка 256) находил недоделанный предмет и отдавал пустой modelindex в BG_CanItemBeGrabbed. ИСПРАВЛЕНО в обеих играх: G_FindLookItem пропускает сущность, которая ещё не ET_ITEM. ПРОВЕРКА: комната стенда с ретейлом, spawn ammo_thermal и item_medpak_instant — уровень жив, оба предмета нарисованы (кадр меняется на 824 и 1615 px в точке перед игроком); smoke/smokejo зелёные. ХВОСТ (не чинил): в первый кадр после spawn сущность ещё ET_GENERAL с modelindex 0 — одно предупреждение «has no surface ... model handle 0» в точке спавна; безвредно, только dev-команда.
- 24.09, 9a2f79bf: ЗАЩИЩЕНО ПОЛОСОЙ smokeretailitems (только на машине с ретейлом, вне LANE_STAGES — в CI ретейла нет; без данных SKIPPED). Комната стенда + ретейл Академии, spawn ammo_thermal и item_medpak_instant, кадр до и после. Проверено тремя способами: обе правки — ok, 1612 px в 0.499,0.831; без FIX-62 — FAILED, 0 px; без FIX-63 — FAILED, BG_CanItemBeGrabbed.
