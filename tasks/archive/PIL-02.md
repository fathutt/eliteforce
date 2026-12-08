---
id: "PIL-02"
title: "Веха D1 — визуальный пилот yavin1b"
status: completed
effort: m
tags: ["pil", "пилот"]
phase: "9 Уровни"
completed_at: 2026-12-08
---

## Задача
Веха D1 — визуальный пилот yavin1b: сборка уровня в FMT-03, PBR .dfm, HDR-бейк, небо/вода/камера, приёмка владельцем
- **Источник:** план ворот DF3-Gates-Plan-2026-12-01.md (СЛОВО ВЛАДЕЛЬЦА 01.12)

## Заметки
- 01.12: ранний визуальный пилот yavin1b до .dfo 2.0 и .dfscript (персонажи временно на Ghoul2, скрипты на ICARUS); STOP на просмотр и приёмку владельцем.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12): сборка yavin1b через Blender 5.2 (чистая геометрия без notex/patches.src, чистая UV1, KHR_lights_punctual, чистые .dfm воды/материалов, HDR-бейк, без старого света); collision.src остаётся до после-пилота.
- 08.12 (D1-PILOT STOP на приёмку владельца): yavin1b собран чистым циклом Blender 5.2 -> df3convert -> df3bake (без patches.src, без старого света/_minlight, с 7 KHR_lights_punctual RAW, чистой UV1 62/67, 3 реальными 2K PBR-сетами FreePBR для streakshale/ground_pbr/treebarkstump + чистыми DF3 liquid water/fall + фиксом порядка стадий alphatest на 9 лиственных .dfm). Замеры: df3migrate 0.46s, Blender clean-uv 1.48s, df3convert 0.33s (68 кластеров, 110 surfs, 78734 tris, 15 lmPages), df3bake 5.73s (15 стр. 256x256, 2 bounces, 798537 grid, peak_lm=14.00, peak_grid=4.52); размер yavin1b.dfw 12M + yavin1b.dfl 35M; файл для Blender: temp/df3/yavin1b_blender_edit.glb (56M, 62/64 текстур). Попутно починен реальный баг Vulkan validation VUID-VkDescriptorImageInfo-imageLayout-00344 на alpha-tested кастерах в RENDER_PASS_SHADOW (vk_shade_geometry.cpp). Живые 8 Vulkan-кадров (960x540, HDR+Bloom+AO+Liquids+CSM, 0 VUID, SAN 0 ASan/UBSan) и контакт-лист готовы к приёмке владельцем; реальный GPU FPS/VRAM в WSL = NOT ASSESSED.
- 08.12 v2 (фиксы по визуальному ревью владельца): (1) починен баг SKY-01 перевёрнутого неба в tr_sky.cpp:203 (proj[5]=-proj[5] для Vulkan NDC) + регрессия в sky_projection_test + пересняты эталоны tools/verify/goldens/ref_*.png и retail_baseline.txt; (2) убран лишний xPI спекуляр на лайтмапах в gen_frag.tmpl (Fs / M_PI), прибрана экспозиция солнца/неба (1.55/0.48) без воскового выжигания в плечо ACES, усилен normal_scale на ground_pbr/streakshale/treebarkstump и добавлен 2K PBR на tree09 (124 ствола) и ymix_b (валуны берега) -> 13 explicit PBR stages; (3) в tools/blender_bridge.py добавлена 55m пространственная нарезка крупных мешей до UV1 (33 стр., 701k текселей vs 294k, + --sun-samples 16) -> гладкие мягкие тени без зубчатой лестницы (цикл Blender 2.07s + df3convert 0.35s + df3bake 10.17s). Проверено: san ctest 74/74, 11/11 Vulkan-гейт (вкл. smokecubemap, smokeskyclouds, smokewater, smokereference, smokedfwgeo, smoke, smokejo, 0 VUID), новый контакт-лист готов к приёмке.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 «пока что не вижу серьезных проблем в v2 - дальше уже редактирование ассетов и тюнинг базы. можем идти дальше»): D1-PILOT принят (PROCEED), финальный фикс лесенки теней шаттла в коммите 86e6a1d3 (18 u/texel + min 28px, 79 стр., 75/75 тестов + smokedfwgeo PASS, 0 VUID).
