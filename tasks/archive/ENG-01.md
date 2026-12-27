---
id: "ENG-01"
title: "Подтянуть апстрим-обновления движка DF3"
status: completed
effort: xl
tags: ["eng", "движок-/-рендер-/-камера"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Подтянуть апстрим-обновления движка DF3 (d6f4994d..18921590: ENG-32..48 — 35mm post-finish, Light Cookies + PBR overlays, BloomMip0 fix, Volumetric Height Fog + Light Shafts, 3-layer character shadows, water dispersion/SSR/lightgrid, prop lightgrid, sky_planet_sun, loading square fix, cin_shot_solver + dfo_facial + gameplay_cam/FPS weapon inertia) без возврата JA/JO/saber кода
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «можешь подтягивать апдейт движка. там куча изменений по камере и рендеру»

## Заметки
- 28.12: подтянуты апдейты DF3 ENG-32..48 (рендер, шейдеры, 3-слойные тени персонажей, 35mm film finish, эмоции dfo_facial, камера FPS/TPS/3-point hero light rig/slerp), ctest 153/153 PASS, ef_smoke.sh PASS, commit d04982c6
