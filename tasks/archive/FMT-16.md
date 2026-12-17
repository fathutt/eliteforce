---
id: "FMT-16"
title: "Перевести NPC_stats/bg_vehicleLoad на .dfscript, снести dfscript_parms"
status: completed
effort: m
tags: ["fmt"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Перевести NPC_stats.cpp и bg_vehicleLoad.cpp на прямой .dfscript, удалить транспилятор dfscript_parms и закрыть FND-100 (снос CGenericParser2 — после FX-15)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/core/game_desc.cpp, src/game/common/sim/{g_itemLoad,g_weaponLoad,wp_saberLoad,NPC_stats,bg_vehicleLoad,dfscript_parms}.cpp, src/client/cl_saber.cpp, src/audio/snd_music.cpp
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): 5 из 7 парсеров ext_data (items.dat, weapons.dat, sabers/*.sab x2, dms.dat) вообще не читают .dfscript, а NPC_stats и bg_vehicleLoad транспилируют .dfscript обратно в Q3-текст (DF3_DfscriptToQ3Parms) и фиксированные буферы 256KB-1MB. Перевести рантайм на прямое чтение .dfscript, убрать cl_saber.cpp, CGenericParser2 и закрыть FND-66/100/102/103/109/110.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): разбито на 3xM: FMT-17 (items/weapons/dms) + FMT-18 (saber/cl_saber) -> FMT-16 (NPC/vehicles/dfscript_parms).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): влита FND-100 — при закрытии FND-100 также поставить проверку границ jediSpeechDebounceTime[playerTeam] в AI_Jedi.cpp, поправить ложный коммент в nametables.cpp:82-87 и проверить не-NPC вызывающих TeamTable.
- 17.12: NPC_stats.cpp и bg_vehicleLoad.cpp переведены на прямое чтение .dfscript через df3::tables::TemplateCatalog (src/game/common/sim/dfscript_tables.h); удалены транспилятор dfscript_parms.{h,cpp}, src/core/ext_data.h, tests/ext_data_test.cpp и фиксированные буферы NPCParms/VehicleParms/VehWeaponParms; JO NPCs.cfg (79 NPC, 48 ключей) переведён в data/jo/template/npcs/npcs.dfscript, смоук-фикстуры — в template/npcs/df3.dfscript; закрыт FND-100 (проверка границ jediSpeechDebounceTime[playerTeam] в AI_Jedi.cpp, кламп TeamTable в NPC_stats/g_turret/g_trigger/g_breakable/g_items/g_svcmds/NPC_spawn, исправлен комментарий nametables.cpp); покрыто tests/npc_vehicle_load_test.cpp (RED->GREEN, 32/32).
