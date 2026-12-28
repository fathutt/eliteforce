---
id: "ENG-04"
title: "Синк визуальных обновлений DF3 ENG-57..61"
status: completed
effort: m
tags: ["eng", "движок-/-рендер"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Синк визуальных обновлений DF3 ENG-57..61 (планеты с облачным слоем/тенями/гало sky_planet_common, 3D ионные двигатели RT_THRUSTER, объёмные световые конусы RT_LIGHT_CONE, дитеринг Bayer, CRT-сканлайны консолей, теневой Rim-Fill персонажей, HitstopState/отдача) и тестирование на катсценах
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «готово, можно забирать и тестировать на катсценах»

## Заметки
- 28.12: перенесены DF3 ENG-57..61 (061da7f9 + 8df5f0ba, GPLv2-only): планеты с облачным слоем/тенями/гало sky_planet_common.h + r_skyPlanet=2 overlay, 3D ионные двигатели RT_THRUSTER и световые конусы RT_LIGHT_CONE на чистом volumetric_cone_pipeline, дитеринг Bayer (r_ditherMode), CRT-сканлайны консолей + LCARS (r_crtScreens), теневой r_charRimFill, HitstopState + 3-осевая отдача в ef2_cgame/cg_gameplay_cam.h; проверено 155/155 ctest + CI + живые Vulkan-кадры катсцен, commit 7ef64177
