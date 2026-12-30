---
id: "ARCH-04"
title: "Волна R-Arch: расшивка бог-слоя hz_server.cpp"
status: pending
effort: l
tags: ["arch", "архитектура-и-производительность"]
phase: "m08-light-release"
---

## Задача
Волна R-Arch: расшивка бог-слоя hz_server.cpp (снятие EXEMPT в check_interface.py, вынос геймплейных тиков/команд в sim, снос VM_Call/дублей HostState::cvars/openFiles[64]), 1x PlayerSnapshot за 20 Гц тик с предвычисленными флагами моделей, слияние hz_world_col.cpp в cm_dfw.cpp, единый DebrisPool, фикс MAX_LOOP_SOUNDS на сшитых картах и снос мёртвого легаси (select.rml, campaign.cpp, Sys_LoadGameDll, .pk3/minizip)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «1. делаем / 2. тоже делаем / 3. идем до конца» (аудит bird_eye_audit_2026_12_30_v2.md)
