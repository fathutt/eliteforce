---
id: "SKY-08"
title: "Заменить градиент неба на CPU Rayleigh+Mie (256x6) и HDRI .ktx2"
status: completed
effort: s
tags: ["sky", "рендер"]
phase: "m06-fx-atmo"
completed_at: 2026-12-15
---

## Задача
Заменить простой градиент в R_BuildGradientSkyCubemap на разовый CPU Rayleigh+Mie при загрузке (256x256x6 RGBA16F) и поддержать HDRI-кубмапы .ktx2 из Blender/Nishita для неземных небес Star Wars (без рантайм-Брюнетона)
- **Источник:** SKY-PROC 08.09
- **Источник кода:** ПРОВЕРЕНО: precomputed_sky.glsl Брюнетона, 478+36 строк, нулевая связность. Q2RTX или JKSunny, GPLv2
- **Файл:** src/render/vulkan/tr_sky.cpp

## Заметки
- ПЕРЕСМОТРЕНО 08.09 после описи ветки. Брали курс на Илэра с нуля - вместо этого берём готовое: precomputed_sky.glsl 478 строк ЧИСТОЙ математики Брюнетона, включает только params.h на 36 строк, ноль трассировки, ноль G-буфера пути. Лицензия GPLv2 БЕЗ 'или новее' - ровно наша. Плюс physical_sky.comp 461 и два .cpp на 2095. Наша работа - только слой ресурсов.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. precomputed_sky.glsl, physical_sky.comp и слово bruneton в дереве отсутствуют — заимствование из RTX-ветки JKSunny не начато.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Прямо следует из SKY-PROC (небо процедурное); сверка 13.09: заимствование из RTX-ветки JKSunny не начато; лицензия GPLv2 совместима с LIC-01. Коммитов и упоминаний в состоянии нет.
- 30.11 (REG-CLEAN, влито SKY-13): единый слой ресурсов неба.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «4. ок»): снят 2.5k-строчный рантайм-Брюнетон из JKSunny (солнце в .dfl статично).
- 15.12: CPU Rayleigh+Mie (g=0.76) 256x256x6 RGBA16F в tr_sky_projection.h/tr_sky.cpp, red-first тест в sky_projection_test.cpp (8469 checks), gate policy+release+tests+smoke+smokejo+smokecubemap+smokereference PASS, commit 61f5ae87.
