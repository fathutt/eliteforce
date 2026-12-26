---
id: "GEO-02"
title: "Склейка всех 17 групп кампаний + 2 единых кораблей-хабов"
status: completed
effort: xl
tags: ["geo", "склейка"]
phase: "m07-geo-pass"
completed_at: 2026-12-26
---

## Задача
Склейка всех 17 групп кампаний + 2 единых кораблей-хабов (uss_enterprise_e и uss_voyager) в Blender 5.2/5.3 с трансляцией скриптов/камер, df3convert и df3bake
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 26.12: полный перевод контента EF1/EF2 в форматы DF3, выход на ретейл-фри и склейка всех 19 локаций/хабов в Blender

## Заметки
- 26.12: все 19 бесшовных миров (6 эпизодов EF1 + единый 20-картовый хаб uss_voyager; 11 эпизодов EF2 + единый 11-картовый хаб uss_enterprise_e) склеены через df3migrate stitch (worldspawn #0, изоляция SURF_NODRAW, блочно-диагональный PVS VIS_, компактный 3D-стек палуб + XY-сетка голопалуб) -> Blender 5.2 clean-uv -> df3convert level (.dfw + Recast .dfnav) -> df3convert floorplan (.dfmap) -> df3bake (HDR + deluxe + IBL, 19/19 baked, 0 fail). Добавлены бесшовные внутримировые переходы в TriggerChangeLevel (stitch_map_*), турболифт без загрузок (stitch_goto_s<N> / $s<N>_spawn), авто-редирект campaign.dfscript в sv_ef2_engine, потолки MAX_GENTITIES=16384 и g_eventlimit=65536, фикс SOLID_BSP для .md3/.dfo и кавычек в ResolveLocString. Проверено: 145/145 ctest (вкл. ef_stitch_test 34/34, episodes_test, turbolift_test), 4/4 меню, 19/19 сшитых миров (ef_walkthrough --mode stitched + Vulkan контакт-листы EF1 13/13 и EF2 12/12), бесшовные хаб-пробы uss_voyager + uss_enterprise_e, smoke_retailfree (эпизоды + хабы), ef_smoke PASS.
