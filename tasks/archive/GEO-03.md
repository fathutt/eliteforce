---
id: "GEO-03"
title: "Parallax mapping по карте высот материала"
status: completed
effort: s
tags: ["geo", "геометрия"]
phase: "m05-render-core"
completed_at: 2026-12-15
---

## Задача
Parallax mapping по карте высот материала (по образцу ioq3 renderergl2/SomaZ r_parallaxMapping); нормалмаппинг сделан
- **§:** 44.5
- **Источник:** находка 32
- **Источник кода:** ПРОВЕРЕНО: ioquake3 code/renderergl2 (GPLv2), проверено 08.09 — параллакс в 8 файлах, lightall_fp.glsl

## Заметки
- r_parallaxMapping + r_forceParallaxBias у somaz
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. нормалмаппинг реализован и включён по умолчанию; параллакс (r_parallaxMapping / r_forceParallaxBias из somaz) не перенесён — ни cvar, ни кода в шейдерах. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_init.cpp:1619 `{ &r_normalMapping, "r_normalMapping", "1", CVAR_ARCHIVE | CVAR_LATCH, "Disable/enable normal mapping" }`, плюс генерация карт нормалей на GPU в code/rd-vulkan/vk_normalmap.cpp:54 `vk_create_compute_normalmap_pipelines()`. Параллакса нет: grep "parallaxMapping|forceParallaxBias" по code/ пуст, grep "parallax" по code/rd-vulkan/shaders/glsl пуст (единственные упоминания parallax — cubemap->parallaxRadius в tr_bsp.cpp:3318, это радиус кубмапы, не parallax mapping).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: Нормалмаппинг сделан и включён (r_genNormalMaps и vk_normalmap.cpp после 55d34f17 сняты, AST-18/VID-03), осталась только половина про параллакс — две задачи в одной строке, одна закрыта. ПРАВКА: «Parallax mapping по карте высот материала (по образцу ioq3 renderergl2/SomaZ r_parallaxMapping); нормалмаппинг сделан». Состояние «открыто».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Нормалмаппинг и параллакс»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S — ~50% уже в коде (dfm.cpp, tr_shader.cpp, PHYS_NORMALHEIGHT, u_global.normalScale.w, r_baseParallax); остались POM-луп в pbr.glsl/gen_frag.tmpl, parallaxBias UBO и cvar (~120 LOC).
- 13.12 (плейтест PIL-04): на yavin1b текущие карты *_n.png (ground_pbr_n, streakshale_n, treebarkstump_n) — RGB без альфа-канала высоты; вместе с POM-лупом в gen_frag.tmpl/pbr.glsl зашить height в альфу *_n.png (см. также новую MAT-задачу на покрытие PBR-карт камня/коры).
- 15.12: POM (6..14 слоёв Steep Parallax + линейная интерполяция + textureGrad) в common/pbr.glsl + gen_frag.tmpl, r_parallaxMapping/r_forceParallaxBias в tr_init.cpp, передача parallaxBias и depth строго для PHYS_NORMALHEIGHT в vk_shade_geometry.cpp. Gate policy+release+tests+smokereference+smoke+smokejo PASS, commit 0c9fa376.
