---
id: "PIL-02"
title: "Веха D1 — визуальный пилот yavin1b"
status: pending
effort: m
tags: ["pil", "пилот", "owner"]
phase: "9 Уровни"
---

## Задача
Веха D1 — визуальный пилот yavin1b: сборка уровня в FMT-03, PBR .dfm, HDR-бейк, небо/вода/камера, приёмка владельцем
- **Блокер:** PIL-01, AMG-03, GEO-09, PBR-45, PBR-48, IBL-01, SKY-09, VOL-06, UI-20, UI-99, CAM-02, BEN-110, слово владельца (приёмка картинки D1)
- **Источник:** план ворот DF3-Gates-Plan-2026-12-01.md (СЛОВО ВЛАДЕЛЬЦА 01.12)

## Заметки
- 01.12: ранний визуальный пилот yavin1b до .dfo 2.0 и .dfscript (персонажи временно на Ghoul2, скрипты на ICARUS); STOP на просмотр и приёмку владельцем.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12): сборка yavin1b через Blender 5.2 (чистая геометрия без notex/patches.src, чистая UV1, KHR_lights_punctual, чистые .dfm воды/материалов, HDR-бейк, без старого света); collision.src остаётся до после-пилота.
- 08.12 (D1-PILOT STOP на приёмку владельца): yavin1b собран чистым циклом Blender 5.2 -> df3convert -> df3bake (без patches.src, без старого света/_minlight, с 7 KHR_lights_punctual RAW, чистой UV1 62/67, 3 реальными 2K PBR-сетами FreePBR для streakshale/ground_pbr/treebarkstump + чистыми DF3 liquid water/fall + фиксом порядка стадий alphatest на 9 лиственных .dfm). Замеры: df3migrate 0.46s, Blender clean-uv 1.48s, df3convert 0.33s (68 кластеров, 110 surfs, 78734 tris, 15 lmPages), df3bake 5.73s (15 стр. 256x256, 2 bounces, 798537 grid, peak_lm=14.00, peak_grid=4.52); размер yavin1b.dfw 12M + yavin1b.dfl 35M; файл для Blender: temp/df3/yavin1b_blender_edit.glb (56M, 62/64 текстур). Попутно починен реальный баг Vulkan validation VUID-VkDescriptorImageInfo-imageLayout-00344 на alpha-tested кастерах в RENDER_PASS_SHADOW (vk_shade_geometry.cpp). Живые 8 Vulkan-кадров (960x540, HDR+Bloom+AO+Liquids+CSM, 0 VUID, SAN 0 ASan/UBSan) и контакт-лист готовы к приёмке владельцем; реальный GPU FPS/VRAM в WSL = NOT ASSESSED.
