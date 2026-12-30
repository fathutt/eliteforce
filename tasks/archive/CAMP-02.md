---
id: "CAMP-02"
title: "Волна B холодного аудита: доведение до ума всех полупустых механик Волны 1-2 на"
status: completed
effort: xl
tags: ["camp", "аудит-/-волна-b-(механики-и-контент)"]
phase: "m08-light-release"
completed_at: 2026-12-30
---

## Задача
Волна B холодного аудита: доведение до ума всех полупустых механик Волны 1-2 на реальных 20 мирах (ShipDeckGraph из stitch_manifest + снятие блокировки ShipCrisisDirector, реальная интеграция UnifiedAiSystem/CoverSlot/CombatHitPipeline/FocusInteractable/Arm IK к LCARS/ZeroG зон/HullBreach/BorgAlcove/Transporter без EV_Remove на квестовых NPC), генерация субтитров dialog_s01e01..s01e08 + uss_voyager, починка битых ссылок .tik/EF1 дропа/реплик Voyager, подключение Weapon Wheel/Datapad Weapons&Inventory/zoom.rml и перевод тестов механик на реальный hazard_server_host под ASan/UBSan
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «1. доводим до ума 2. идем ... 4. согласен. можешь сразу раскидать все по субагентам» (холодный аудит 7 субагентов 29.12)

## Заметки
- 30.12: Волна B холодного аудита выполнена силами 4 параллельных субагентов (B1: снята 100%-блокировка ShipCrisisDirector через HasBlockingForcefieldNearPlayer + PopDispatchedEvents -> реальные DmgCascadeManager::TriggerExplosion/HullBreach/TriggerTemporaryGravityFailure, реальные непересекающиеся сектора ShipDeckGraph по границам спавна 20 миров, удаление фейкового алькова 9001 и спавн реальных простреливаемых BorgAlcove + bounded Zero-G/HullBreach, починка TransporterEnhancer Reinforcement/SupplyCrate/EvacuateWounded без EV_Remove на квестовых NPC, тик волн HolodeckSimManager и очистка дублей HubScheduleManager; B2: UnifiedAiSystem playerPos + InferFactionForActor по модели + 1/tick дедупликация + AutoPopulateFromWorld CoverSlots из HelperNode/PathNode/стен, CombatHitPipeline на мировых выстрелах в weapon_fire.cpp, FocusInteractableManager::AutoPopulateFromWorld с очисткой мёртвых сущностей, ActorActingManager::AutoBindHubHandIk к панелям LCARS через trace, живое обновление HP/rebind в SquadCommandManager с boundToLiveActor и 64-бит ключи сканов ProgressionSystem; B3: экспорт ownedWeapons/ownedInventory/zoomMode/useableHint через PlayerSnapshot -> cgame -> wheel.rml/PADD WEAPONS&INVENTORY/zoom.rml/#hud-use при сохранении потолка 394/394; B4: tools/migrate/gen_ef1_subtitles.py -> 1 887 реплик субтитров в 9 новых паках dialog_s01e01..s01e08 + uss_voyager, фикс borg_sphere_corridor, captainproton, 123 битых .tik-ссылок, мостик Вояджера tuvok/vulcan, hub_schedule.dfscript в git и удаление 16 MP-файлов dm_* из data/ef2). Проверено: 0 предупреждений Clang, 170/170 ctest PASS, живой hz_server_test PASS с live-world проверками ShipDeckGraph/CoverSlots/FocusInteractable/BorgAlcove/ownedWeapons, 8/8 CI-гейтов PASS, ef_asset_audit PASS.
