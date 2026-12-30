---
id: "TACT-01"
title: "Волна 3B — гаджеты 24 века и командные комбо внутри"
status: completed
effort: l
tags: ["tact", "тактика-/-отряд"]
phase: "m08-light-release"
completed_at: 2026-12-30
---

## Задача
Волна 3B — гаджеты 24 века и командные комбо внутри ShipDeckGraph/UnifiedAiSystem/SQUAD-01/TRANS-01/CombatHitPipeline: 3D-проводка EPS сквозь стены в сканере трикодера + взлом турелей, голографическая приманка Holo-Decoy (RF_HOLOGRAM + агр WorldPerception), тактический маяк транспортера (вызов турели/припасов или короткий site-to-site телепорт) и техно-комбо детонации отряда Челла/Джурот/Корбана
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «все подтверждаю. и еще, не помню, была ли такая идея: сделать различные режимы для корабля - красная тревога, желтая тревога итд»

## Заметки
- 30.12: Holo-Decoy (перехват агро в UnifiedAiSystem + бирюзовая RF_HOLOGRAM-проекция в cg_main.cpp), взлом турелей (HackTurretToFriendly), тактический транспортный маяк TRANS-01 (BeamAutoTurret, BeamSupplyCrate, SiteToSiteBlink), тех-комбо отряда в стиле Mass Effect (ChellEpsOverload, JurotTachyonWave, KorbanSuppressFire в SquadCommandManager + CombatHitPipeline) и 3D EPS X-ray лучи в трикодере (CG_Diegetic_RenderEpsConduits). Верификация: tact01_gadgets_combos_test 126/126 PASS, ctest 174/174 PASS, live Vulkan r_validation=1 EF2+EF1 VUID=0/0 утечек.
