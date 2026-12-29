---
id: "REF-08"
title: "Снос остатков подсистем транспорта DF3/JA из ядра движка"
status: completed
effort: s
tags: ["ref", "движок"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Снос остатков подсистем транспорта DF3/JA из ядра движка (BUTTON_VEH_SPEED, vehicleAngles/vehicleArmor/m_iVehicleNum в q_shared.h, секции vehicles/vehicle_weapons в game_desc.{h,cpp}) без поломки сюжетных EF2 Vehicle/StationaryVehicle
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 29.12: «а все подсистемы транспорта DF3 из движка, думаю, можно вообще убрать»

## Заметки
- 29.12: DF3/JA vehicle leftovers removed + SKY-01 fixed; verified by ctest + hz_server_test + ef_asset_audit
