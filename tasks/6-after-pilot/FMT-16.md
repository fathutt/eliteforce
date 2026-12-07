---
id: "FMT-16"
title: "Прямой .dfscript для всех ext_data без транспиляции и cl_saber"
status: pending
effort: l
tags: ["fmt"]
phase: "3 Данные"
---

## Задача
Прямой .dfscript для всех ext_data без транспиляции и cl_saber
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/core/game_desc.cpp, src/game/common/sim/{g_itemLoad,g_weaponLoad,wp_saberLoad,NPC_stats,bg_vehicleLoad,dfscript_parms}.cpp, src/client/cl_saber.cpp, src/audio/snd_music.cpp
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): 5 из 7 парсеров ext_data (items.dat, weapons.dat, sabers/*.sab x2, dms.dat) вообще не читают .dfscript, а NPC_stats и bg_vehicleLoad транспилируют .dfscript обратно в Q3-текст (DF3_DfscriptToQ3Parms) и фиксированные буферы 256KB-1MB. Перевести рантайм на прямое чтение .dfscript, убрать cl_saber.cpp, CGenericParser2 и закрыть FND-66/100/102/103/109/110.
