---
id: "ARCH-04"
title: "Волна R-Arch: расшивка бог-слоя hz_server.cpp"
status: completed
effort: l
tags: ["arch", "архитектура-и-производительность"]
phase: "m08-light-release"
completed_at: 2026-12-30
---

## Задача
Волна R-Arch: расшивка бог-слоя hz_server.cpp (снятие EXEMPT в check_interface.py, вынос геймплейных тиков/команд в sim, снос VM_Call/дублей HostState::cvars/openFiles[64]), 1x PlayerSnapshot за 20 Гц тик с предвычисленными флагами моделей, слияние hz_world_col.cpp в cm_dfw.cpp, единый DebrisPool, фикс MAX_LOOP_SOUNDS на сшитых картах и снос мёртвого легаси (select.rml, campaign.cpp, Sys_LoadGameDll, .pk3/minizip)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «1. делаем / 2. тоже делаем / 3. идем до конца» (аудит bird_eye_audit_2026_12_30_v2.md)

## Заметки
- 30.12: Волна R-Arch завершена: вычищены #define HAZARD_SIM_MODULE 1 и все 20 внутренних #include sim/ из hz_server.cpp (-501 LOC, вынесены в src/game/sim/hz_sim_bridge.cpp), удалено слепое EXEMPT из check_interface.py (жёсткий allowlist только на sim_public.h, потолок 343/343), PlayerSnapshot кэшируется 1 раз за 20 Гц тик с единым CG_GetFramePlayerSnapshot() в cgame, предвычислены modelFacialProfileFlags, убраны per-frame std::string-аллокации и 131 КБ буферы touch, слит дубликат коллизий hz_world_col.cpp (-1 104 LOC) в единый разделяемый cm_dfw.cpp (0 дублей .dfw в RAM), объединён DebrisPool (320 кусков, снос gDmgDebrisPool -121 LOC), починен MAX_LOOP_SOUNDS=64 (Top-K вытеснение дальних звуков), снесены Sys_LoadGameDll (-140 LOC), VM_Call packing, лишние GetStats() в sv_engine.cpp и хвосты Ghoul2/Outcast. Верификация: 770/770 Clang 0 предупреждений в src/, arch04_perf_layering_test PASS, ctest 177/177 PASS, live hz_server_test OK, все CI-гейты PASS, live Vulkan r_validation=1 EF2+EF1 VUID=0/0 утечек.
