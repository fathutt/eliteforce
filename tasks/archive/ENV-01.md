---
id: "ENV-01"
title: "Подключение всех перенесённых фич DF3 в миры и геймплей EF1+EF2"
status: completed
effort: l
tags: ["env", "атмосфера-/-визуал-/-физика"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Подключение всех перенесённых фич DF3 в миры и геймплей EF1+EF2: .cube 3D LUT + post_process_volume под биомы, атмосферные 3D-частицы air_particles, орбитальные планеты sky_orbital/sky_horizon, двигатели/конусы misc_thruster/misc_light_cone, трава surfaceSprites на наружных планетах (SFA, Attrexian, Drull, Forge и др.) и физические Jolt-обломки от взрывов debris_pool
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «подтверждаю. ... не подключенные фичи подключаем, включая траву и обломки от взрывов»

## Заметки
- 29.12: движковая подвязка JoltPhysics DebrisPool завершена: cg_ragdoll.{h,cpp} подключает DebrisPool::InitShared к общему PhysicsWorld (.dfw коллизия), cg_fx_host.cpp спавнит 3D-обломки/искры/дым на взрывах (ClassifyExplosionDebris + cg_camera_test), cg_main.cpp рендерит батчем GPU-instanced FX (cl_debris 1). Осталась только контентная расстановка по картам (LUT, surfaceSprites, air_particles, планеты, двигатели).
- 29.12: СЛОВО ВЛАДЕЛЬЦА 29.12: «знаешь, что еще надо посмотреть: процедурная генерация звездного поля (можно взять готовую у df3) и варп-эффект в виде пролетающих за бортом звездных полос (думаю, в сети полно вариантов реализации). и стартуем с остальными задачами» — включено в ENV-01 (апгрейд процедурного звёздного поля DF3 в skyorbital.frag + GPU Warp Starfield Streaks для иллюминаторов хабов, космоса и CIN-03).
- 29.12: апгрейд процедурного звёздного поля DF3 (4-слойные звёзды O/B/A/F/G/K/M + галактическая туманность) и GPU Warp Starfield Streaks (evalWarpStreaks, 3 глубины, доплеровский сдвиг, защита полюса, r_skyWarp/r_skyWarpDir/skyplanet warp/RDF_HYPERSPACE) в skyorbital.frag + tr_sky_orbital.h + tr_sky.cpp; сгенерированы 6 биомных 17^3 3D .cube LUT (data/shared/luts/) и grass_tuft.png (tools/migrate/gen_env01_assets.py); подключены per-world пресеты LUT/air_particles/sky_orbital/warp_cruise для всех 20 миров EF1+EF2 (campaign.dfscript + ef_campaign_config + refdef_t + vk_bloom/tr_WorldEffects) и авто-трава surfaceSprites на наружном рельефе (tr_shader.cpp); проверено в sky_orbital_test, wave2b_camp_env_cam_test (169/169 ctest) и живом Vulkan r_validation=1 на uss_enterprise_e и s02e01_sfa (0 VUID, 0 утечек), commit 7f5d4b95
