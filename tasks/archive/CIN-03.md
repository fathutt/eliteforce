---
id: "CIN-03"
title: "Проверить widescreen-FOV в режиме in_camera"
status: cancelled
effort: s
tags: ["cin", "кадр"]
---

## Задача
Проверить widescreen-FOV в режиме in_camera
- **§:** 2.1
- **Источник:** решение

## Заметки
- СНЯТО 27.08 сверкой: дыры нет — все три ветки камеры идут через CG_CalcFOVFromX с cg_fovAspectAdjust, ровно как обычный вид. Проверять нечего.
- FOV приходит из ICARUS-скрипта, вероятная дырка
- СВЕРКА 27.08 по дереву cd9d076: ПРОТУХЛА. Дырки нет: FOV из ICARUS-скрипта проходит ровно через ту же функцию с cg_fovAspectAdjust, что и обычный вид. Проверять нечего. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_camera.cpp:1172, 1187 и 1191 — все три ветки камеры (ROFF-FOV, ZOOMING, покой) заканчиваются вызовом "CG_CalcFOVFromX( ... )"; games/ja/cgame/cg_view.cpp:1249-1258 "qboolean CG_CalcFOVFromX( float fov_x ) { if ( cg_fovAspectAdjust.integer ) { ... fov_x = atan( tan( desiredFov*M_PI / 360.0f ) * baseAspect*aspect )*360.0f / M_PI; }".
