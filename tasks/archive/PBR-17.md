---
id: "PBR-17"
title: "HDR lightmap: перезапекание в q3map2 с -hdr либо RGBM"
status: cancelled
effort: l
tags: ["pbr"]
cancelled_at: 2026-09-08
---

## Задача
HDR lightmap: перезапекание в q3map2 с -hdr либо RGBM
- **Блокер:** PBR-02
- **Источник:** роадмап §9
- **Источник кода:** КАНДИДАТ: то же, что PBR-05

## Заметки
- 3-5 нед

Перенесено 25.08 из docs/backlog/tasks.tsv, который был вторым реестром и удалён; там эта строка была PBR-10. Номер сменился: PBR-10 в xlsx уже занят другой задачей - это и была причина слияния.
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Развилка формата фактически решена в пользу внешних float-страниц (.hdr), а не RGBM: движок их грузит, r_hdr по умолчанию 2 (tr_init.cpp:1546) и есть лейн smokehdrlightmap, поймавший segfault на первой настоящей карте. Осталась только асcетная половина - перезапекание в q3map2 с -hdr. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_bsp.cpp:321-322 "Com_sprintf(filename, sizeof(filename), \"maps/%s/lm_%04d.hdr\", worldData.baseName, 0); R_LoadHDRImage(filename, &externalLightmap, &lightmapWidth, &lightmapHeight);"; code/rd-vulkan/tr_local.h:27 "#define HDR_DELUXE_LIGHTMAP"; tools/ci/local.sh:1364-1386 "The other half of the lightmap fork: an EXTERNAL HDR page. ... Radiance floats instead of bytes, an R16G16B16A16_SFLOAT image instead of RGBA8" + stage_smokehdrlightmap.
- 08.09 ПЕРЕОЦЕНКА — СВЕСТИ: Дубль PBR-10 по смыслу.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «устарела», уверенность высокая. ОСНОВАНИЕ: Переоценка 08.09 в самой строке: «СВЕСТИ: дубль PBR-10 по смыслу»; оставшаяся «ассетная половина — перезапекание в q3map2 с -hdr» отменена решением владельца 15.09 (свой бейкер, PBR-45). ПРАВКА: Статус снято: «дубль PBR-10; перезапекание — PBR-45».
