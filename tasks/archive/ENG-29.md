---
id: "ENG-29"
title: "Fix ultrawide fullscreen resize sync and cinematic pillarbox tile-clear"
status: completed
tags: ["eng"]
completed_at: 2026-12-23
---

## Задача

## Заметки
- 23.12: Починен баг ультраширокого (32:9 5120x1440) фулскрина и CIN-02 катсцен: (1) CG_TileClear (cg_drawtools.cpp) переведён с сырых пикселей + backTileShader в SPACE2D_FRAME на точные чёрные поля в SPACE2D_SCREEN через df3_cam::ComputeViewportMarginRects (cam_spline.h/.cpp) с защитой и при cg_draw2D=0 (cg_draw.cpp); (2) добавлен SDL_SyncWindow перед SDL_GetWindowSizeInPixels в WIN_Resize и WIN_SetFullscreen (sdl_window.cpp); (3) vk_create_swapchain/vk_restart_swapchain (vk_swapchain.cpp, vk_init.cpp) пересчитывают vk_set_render_size, vk_set_blit, screenMap и R_Set2DRatio до пересоздания вложений и пост-пайплайнов. cam_spline_test red->green, ctest 155/155, гейты policy/release/tests/smoke/smokejo/smokeresize/smokewide/smokecutscene PASS.
