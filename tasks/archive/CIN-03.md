---
id: "CIN-03"
title: "Секвенсор постановки, блокинга катсцен и космических боёв Hazard Engine"
status: completed
effort: xl
tags: ["cin", "камера-/-катсцены"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Секвенсор постановки, блокинга катсцен и космических боёв Hazard Engine: единый декларативный таймлайн .dfscript с живым hot-reload/скраббингом/in-engine фликамерой, кривые полёта кораблей с автокреном и тягой, хардпоинты .dfo для фазеров EnergyBeam и торпед, 3-точечный космический свет по шотам, ударные вспышки щитов, бортовые/chase/flyby/rack-focus камеры и обмен блокингом с Blender
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «думаю, стоит добавить еще один фокус: заточить движок под постановку и блокинг катсцен, особенно космических боев»

## Заметки
- 29.12: Реализован секвенсор постановки катсцен и космических боёв Hazard Engine: 3-точечный космический свет по шотам + автофоллбек для skyportal/RF_SPACE_LIGHT (починил чёрный силуэт USS Dallas в s02e02_uss_dallas), Catmull-Rom сплайны кораблей с автокреном и связкой тяги RT_THRUSTER, хардпоинты .dfo (LerpTag) для EnergyBeam и самонаводящихся торпед, локализованная эллипсоидная вспышка щита DF3_OVERLAY_SHIELD_HIT (gen_frag.tmpl oMode=7), кинокамеры attach/track/track_pair/flyby/dof_actor, живой режиссёр (cin_pause/seek/rate/shot/freecam/dumpkey/reload + hot-reload .dfscript) и Blender-экспортер tools/cin/blender_export_cin.py. Проверено: 236/236 space_cin_test, 158/158 ctest, 6/6 CI gates, live Vulkan r_validation=1 (0 VUID, 0 leaks).
