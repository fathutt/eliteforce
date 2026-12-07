---
id: "SKY-01"
title: "Полноэкранный проход неба вместо шести тесселированных граней"
status: completed
effort: m
tags: ["sky", "рендер"]
phase: "4 Рендер"
completed_at: 2026-12-07
---

## Задача
Полноэкранный проход неба вместо шести тесселированных граней
- **Источник:** заявка пользователя 31.08
- **Файл:** src/render/vulkan/tr_sky.cpp, tr_sky_projection.h, assets/shaders/glsl/skycube.frag
- **Источник кода:** ПОГЛОЩЕНА 08.09: полноэкранный проход неба целиком входит в SKY-08 + SKY-13. Отдельной работы не остаётся

## Заметки
- Сейчас RB_StageIteratorSky режет видимые sky-поверхности по шести плоскостям (ClipSkyPolygon), тесселирует каждую грань 8x8 (SKY_SUBDIVISIONS) и рисует шесть сеток квадов из точки взгляда. Замена: один полноэкранный треугольник, направление луча на пиксель из обратной view-матрицы, куб сэмплится по направлению. Уходят ClipSkyPolygon, MakeSkyVec, весь SKY_SUBDIVISIONS, разная плотность текселей у центра грани и у угла, и последние следы швов. Куб уже собирается: r_skyCubemap=1 по умолчанию, R_BuildSkyCubemap в tr_sky.cpp, ориентация из тех же двух таблиц, что и коробочный путь (tr_sky_projection.h, с тестом друг против друга). Нужен только рисующий проход. ОТКАТ ОБЯЗАТЕЛЕН: R_BuildSkyCubemap требует шесть квадратных граней одного размера и молча возвращает NULL, если их нет - у ретейлового textures/skies/stars на диске только stars_rt.jpg. ВНИМАНИЕ: не путать с легаси-строкой SKY-2 (свой облачный слой), это разные задачи - номера отличаются одним нулём. Разбор: claude/JKX-Starfield.md
- СВЕРКА 13.09 по дереву 0c8fbe0: ЧАСТИЧНО, и посылка строки устарела. Рисующий проход по кубу УЖЕ ЕСТЬ: tr_sky.cpp:402 static uint32_t R_SkyCubePipeline( void ), DrawSkySideCube, skycube.frag:19. Осталась ровно замена сетки на полноэкранный треугольник: tr_sky.cpp:1319 RB_ClipSkyPolygons( &tess ); и tr_sky.cpp:29 #define SKY_SUBDIVISIONS 8 на месте.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: ИСТ.КОДА 08.09 объявил строку поглощённой SKY-08+SKY-13, но сверка 13.09 показала, что куб-проход уже есть (R_SkyCubePipeline, skycube.frag) и остаток — именно замена сетки шести граней полноэкранным треугольником, которой нет ни в SKY-08 (наполнение куба), ни в SKY-13 (слой ресурсов). Файлы со старыми путями code/rd-vulkan. ПРАВКА: Статус частично. «Заменить сетку неба (RB_ClipSkyPolygons, SKY_SUBDIVISIONS) полноэкранным треугольником, сэмплящим уже собранный куб; проверка — утверждение (ноль вызовов ClipSkyPolygon, один draw неба), а не кадр (BENCH-PIC-01); при кубе, который не собрался, — громкий отказ, а не молчаливый NULL». Файл: src/render/vulkan/tr_sky.cpp, tr_sky_projection.h, assets/shaders/glsl/skycube.frag. Снять пометку «поглощена» из ИСТ.КОДА.
- ФАЙЛ 24.09 по ревью 23.09: было «code/rd-vulkan/tr_sky.cpp, code/rd-vulkan/tr_sky_projection.h»
- 07.12: fullscreen 1-draw sky triangle (skyfullscreen.vert + TYPE_SKY_FULLSCREEN + SkyBuildFullscreenRayMatrix), strict 6-face cubemap validation with ERR_DROP on incomplete 1..5/6, removed 6-face tessellation and redundant 2D outerbox loads; sky_projection_test + smokecubemap/smokeskyclouds/smokeshipsky/smokebackdrop/smokereference PASS, commit 512c73cf
