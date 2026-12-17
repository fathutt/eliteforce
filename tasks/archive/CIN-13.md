---
id: "CIN-13"
title: "Кнопка пропуска катсцены пропускает её целиком, а не по частям"
status: completed
effort: s
tags: ["cin", "кинематика"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
Сделать так, чтобы удержание кнопки пропуска катсцены пропускало всю цепочку видео/внутриигровых сцен целиком до возврата управления игроку, а не по одному сегменту (убрать разрыв skippingCinematic на границах видео и сцепленных camera_disable/camera_enable, автозапуск cinematicSkipScript для сцепленных сцен, убрать случайную отмену пропуска повторным удержанием)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 17.12
- **Файл:** src/client/cl_cin.cpp; src/game/common/cgame/cg_camera.cpp; src/game/common/sim/g_active.cpp; src/game/common/sim/Q3_Interface.cpp

## Заметки
- 17.12 (СЛОВО ВЛАДЕЛЬЦА): кнопка пропуска катсцены должна пропускать её целиком, а не по частям.
- 17.12: кнопка пропуска катсцены пропускает всю цепочку видео и сцепленных camera_enable сцен до возврата управления игроку (src/core/cinematic_skip.h, cl_cin.cpp, cg_camera.cpp, g_active.cpp, Q3_Interface.cpp, g_svcmds.cpp): снят сброс skippingCinematic на границах видео и в CGCam_Disable (грейс 3 тика !in_camera), автозапуск cinematicSkipScript в сцепленных сценах, убрана отмена пропуска повторным удержанием. Покрыто cinematic_skip_test + smokecutscene + smokelevelreset.
