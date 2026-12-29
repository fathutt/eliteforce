---
id: "CAMP-01"
title: "Системная раскатка новых Star Trek-механик"
status: completed
effort: xl
tags: ["camp", "кампании-ef1+ef2"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Системная раскатка новых Star Trek-механик (ZEROG-01, DMG-01, SQUAD-01, EPS-01, BORG-01, TRANS-01, PROG-01) с вертикального среза на все ключевые эпизоды обеих кампаний поверх финальных сшитых карт (USS Dallas, Attrexian Station, Borg Sphere/Cube, Terran Dreadnought, Voyager Boarded, Romulan/Klingon Outpost и др.)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 29.12: «все ок, заводим. по AUDIO-01 смотри реализацию пайплайна и метод "катушек" у df3. я бы еще, наверное, добавил задачу на процедурную мимику, эмоции, взаимодействие npc с тач-панелями итд - так как у нас большой упор на кинематографичность катсцен»

## Заметки
- 29.12: системная раскатка всех Star Trek-механик на все 20 сшитых миров EF1+EF2 через src/game/sim/campaign_mechanics.{h,cpp} (вызов в G_SpawnEntities): профили ShipDeckGraph + ShipCrisisDirector (Siege/Derelict/Off, CRISIS_EXEMPT для хабов/мостиков), EpsGridManager, BorgAdaptation/BorgAlcoveRegistry, ZeroG, привязка состава SquadCommandManager (EF1+EF2), CloakSystem для ромуланского финала, HubSchedule и профили актёрки/лиц ACT-01; проверено в wave2b_camp_env_cam_test (169/169 ctest), hz_server_test и ef_asset_audit, commit 7f5d4b95
