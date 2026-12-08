---
id: "FMT-16"
title: "Перевести NPC_stats/bg_vehicleLoad на .dfscript, снести dfscript_parms"
status: pending
effort: m
tags: ["fmt"]
phase: "m02-world-maps"
dependencies: ["FMT-17", "FMT-18"]
---

## Задача
Перевести NPC_stats.cpp и bg_vehicleLoad.cpp на прямой .dfscript, удалить транспилятор dfscript_parms и закрыть FND-100 (снос CGenericParser2 — после FX-15)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/core/game_desc.cpp, src/game/common/sim/{g_itemLoad,g_weaponLoad,wp_saberLoad,NPC_stats,bg_vehicleLoad,dfscript_parms}.cpp, src/client/cl_saber.cpp, src/audio/snd_music.cpp
- **Источник кода:** ours
- **Блокер:** FMT-17, FMT-18

## Заметки
- 07.12 (аудит проход 2): 5 из 7 парсеров ext_data (items.dat, weapons.dat, sabers/*.sab x2, dms.dat) вообще не читают .dfscript, а NPC_stats и bg_vehicleLoad транспилируют .dfscript обратно в Q3-текст (DF3_DfscriptToQ3Parms) и фиксированные буферы 256KB-1MB. Перевести рантайм на прямое чтение .dfscript, убрать cl_saber.cpp, CGenericParser2 и закрыть FND-66/100/102/103/109/110.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): разбито на 3xM: FMT-17 (items/weapons/dms) + FMT-18 (saber/cl_saber) -> FMT-16 (NPC/vehicles/dfscript_parms).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): влита FND-100 — при закрытии FND-100 также поставить проверку границ jediSpeechDebounceTime[playerTeam] в AI_Jedi.cpp, поправить ложный коммент в nametables.cpp:82-87 и проверить не-NPC вызывающих TeamTable.
