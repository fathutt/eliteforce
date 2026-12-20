---
id: "PRF-05"
title: "Аудит Pack B: высокий FPS (120-240 Гц), ввод SDL3, widescreen HUD и Jolt fixed-step"
status: completed
tags: ["prf", "client"]
phase: "m09-dist-release"
completed_at: 2026-12-20
---

## Задача
Убрать FPS-зависимости и проблемы ввода/экрана из аудита 20.12: субпиксельный аккумулятор мыши SDL3 + Alt-Tab Key_ClearStates + Ctrl mod + HiDPI WIN_Resize + IN_Restart + cl_input (abs/cinematic usercmd); замороженная тряска зарядки CAM-03 (cg_weapons.cpp); cg_camera subjectSpeed; квадратичный fade 4 тинтов Силы + CG_ScreenHeight; дебаунс Force Speed LE_FADE_MODEL и 6 per-frame FX/звуков; CWindZone по dt; центрирование centerprint/scrolltext/credits на 16:9/21:9 + overflow CG_ScrollText; 20-FPS баги спидера/истребителя/lean/ног/player-smoothing; fixed-timestep Jolt; убрать мёртвые r_subdivisions/r_nocurves из настроек.
- **Источник:** Глубокий аудит кодовой базы (20.12.2026), Pack B
- **Файл:** src/platform/sdl/sdl_input.cpp, sdl_window.cpp, src/client/cl_input.cpp, cl_options.cpp, src/game/common/cgame/, src/game/common/sim/SpeederNPC.cpp, FighterNPC.cpp, src/render/vulkan/tr_WorldEffects.cpp, src/server/sv_physics.cpp

## Заметки
- 20.12: закрыт Pack B (субпиксельный аккумулятор мыши SDL3 + Alt-Tab Key_ClearStates + Ctrl mod + HiDPI WIN_Resize + IN_Restart; cl_input m_filter/fabs/cinematic usercmd; CGCam_SustainShake + subjectSpeed + moveDir; cg_view smoothCamera/dt/horzOffset trace; линейный fade 4 тинтов Силы + CG_ScreenHeight; widescreen centerprint/scrolltext/credits + CG_ScrollText overflow; дебаунс Force Speed/FX/звуков + PW_SHOCKED brightness + CFxOneFrame; CWindZone по dt; 20-FPS фиксы спидера/истребителя/lean/ног/player-smoothing; Jolt fixed-timestep 60Hz; удалены мёртвые r_subdivisions/r_nocurves из меню настроек). san+release+ctest+CI зелёные.
