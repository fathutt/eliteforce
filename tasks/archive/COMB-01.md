---
id: "COMB-01"
title: "Волна 3A — тактические боевые приёмы внутри"
status: completed
effort: l
tags: ["comb", "бой-/-ии"]
phase: "m08-light-release"
completed_at: 2026-12-30
---

## Задача
Волна 3A — тактические боевые приёмы внутри WeaponOverheatSystem/CombatHitPipeline/UnifiedAiSystem: выброс перегретой термокатушки Phaser Overload Toss (при heat >= 65%, сброс перегрева в 0%, паника ИИ через NavCostField, кд 14 с / 2x у крио-труб), рикошеты фазерных лучей от силовых полей и отстрел уязвимых модулей врагов (щитовой узел Боргов, клоак Ромуланцев, сенсор турелей)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «все подтверждаю. и еще, не помню, была ли такая идея: сделать различные режимы для корабля - красная тревога, желтая тревога итд»

## Заметки
- 30.12: Реализована Волна 3A (боевые приёмы внутри WeaponOverheatSystem / CombatHitPipeline / BorgAdaptation / CloakSystem / UnifiedAiSystem): выброс перегретой термокатушки Phaser Overload Toss (команда overload_toss, порог heat >= 65%, сброс перегрева в 0%, кд 14 с / 2x у крио-труб/репликаторов, паника ИИ через RegisterThermalCoreHazard в NavCostField, радиальный взрыв со срывом адаптации Боргов и детонацией консолей DMG-01), рикошеты лучей от силовых полей (EvaluateBeamRicochet, до 2 отскоков 0.85x, подключено в weapon_fire.cpp) и отстрел уязвимых модулей врагов (BorgShieldNode -> BreakDroneAdaptation 12с, RomulanCloakGenerator -> DisableCloakPermanently, TurretOpticalSensor -> TriggerTurretBlindBerserk 8с, подключено в actor_combat.cpp); comb01_tactical_combat_test 99/99 PASS.
