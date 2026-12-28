---
id: "REF-02"
title: "Волна R2: снос ~11.5k+ LOC мёртвого кода 1999–2003 и Star Wars"
status: completed
effort: l
tags: ["ref", "движок-/-чистка-легаси"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Волна R2: снос ~11.5k+ LOC мёртвого кода 1999–2003 и Star Wars (mp_*.hpp, BotLib, viewthing, ipfilter, ScriptThread, minizip/.pk3, qfiles.h, glRefConfig_t, G2CollisionMap/saberInfo_t, G2API_*, script_vm, campaign, JA-утилиты/RML/atst), статическая ef2_fgame без QVM Trap(), uint64 drawSurf::sort, динамические таблицы Morpheus VM, чистка ~3.5 ГБ мусора в data/ (141 .dfl, 26853 .png с поддержкой .ktx2 в df3bake, MP/UI ретейла) и единый campaign.dfscript
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «1. выкидываем»; «2. делаем отдельную тяжелую волну по настоящей сшивке. единый масштаб берем. возвращаем, геймплей трогаем, запрет сними. во втрой игре враги тоже не шевелятся). агрессивно переводим все катсцены на наш режиссер - все равно будем переделывать их все. эффекты точно заменяем»; «hud ставить только в правую часть экрана и подавать, как данные с визора + хроматические аберрации»

## Заметки
- 28.12: снесено 23 мёртвых файла (~6k+ LOC: engine/api/g_public.h, viewthing, ipfilter, 16 BotLib-заголовков + ~200 указателей game_import_t, G2CollisionMap[16] из trace_t, glRefConfig_t, retail_{maps,shot}.sh; ef2_fgame оставлен hidden SHARED для изоляции символов q_shared.c); uint64_t drawSurf_t::sort (MAX_CUBEMAPS=1023, 65535 entities, 6-byte radix sort); динамические таблицы Morpheus VM (strings/functions/131072 statements/32000 regs); нативный .ktx2 (RGBA8+BC7) в df3bake + ef_asset_audit; вычищено 27 801 мёртвый файл (3.43 ГБ) в data/; 157/157 ctest, ef_asset_audit PASS, живой Vulkan EF1+EF2 (0 пропусков/0 утечек), commit 2b837031.
