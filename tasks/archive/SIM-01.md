---
id: "SIM-01"
title: "Волна R-Sim: фикс затирания сейвов (ConfigureForMap/PostLoad/Archive), замыкание"
status: completed
effort: l
tags: ["sim", "симуляция-и-ии"]
phase: "m08-light-release"
completed_at: 2026-12-30
---

## Задача
Волна R-Sim: фикс затирания сейвов (ConfigureForMap/PostLoad/Archive), замыкание UnifiedAiSystem на движение/укрытия/бой/Holo-Decoy и HackTurret, живые Entity*/трассы мира для ThermalCore, AutoTurret, SupplyCrate, Blink, CryoPipe/PlasmaCoil и реальных LCARS-дверей без фантомных узлов entNum=-1
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «1. делаем / 2. тоже делаем / 3. идем до конца» (аудит bird_eye_audit_2026_12_30_v2.md)

## Заметки
- 30.12: Волна R-Sim завершена: устранён сброс загруженных менеджеров через ConfigureForMap при загрузке сейва (SAVEGAME_VERSION=13 + RestoreMapMetadataForLoad + вызов ge->PostLoad() в ReadLevelSave + Archive/Reset для WeaponOverheatSystem, CombatHitPipeline, UnifiedAiSystem, BorgAdaptation, SquadCommand, TransporterEnhancer), замкнут UnifiedAiSystem::EvaluateActorIntent на живое движение/укрытия/Holo-Decoy/крио-замедление/подавление и реальную смену фракции взломанных турелей, удалены фантомные узлы entNum=-1 в воздухе, подключены G_ToggleSectorForcefieldDoors, G_Trace для ActiveThermalCore и SiteToSiteBlink, боевой тик/FuncBeam автотурели и подбор ящика снабжения, урон оружия по CryoPipe/PlasmaCoil и AoE комбо-детонаций. Верификация: sim01_reality_wiring_test 83/83 PASS, ctest 175/175 PASS, live hz_server_test OK, все CI-гейты PASS.
