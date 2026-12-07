---
id: "SKY-09"
title: "Определение неба в формате карты вместо skyParms и шести картинок"
status: completed
effort: m
tags: ["sky", "формат"]
phase: "3 Данные"
completed_at: 2026-12-07
---

## Задача
Определение неба в формате карты вместо skyParms и шести картинок
- **Источник:** SKY-PROC 08.09
- **Источник кода:** ПРОВЕРЕНО: нет. Наша архитектура
- **Эпик: разбор:** небо в формате карты

## Заметки
- Параметры атмосферы, солнце, слои облаков, ссылка на дальнюю сцену. Ни одного имени картинки. По FMT-PROFILE - профильное поле, одно на все три игры.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. Небо по-прежнему через skyParms и шесть картинок: tr_shader.cpp:2478 static void ParseSkyCubemap( const char *outerbox ).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Следует из SKY-PROC, СВЕРКА 13.09: небо всё ещё через skyParms/ParseSkyCubemap. Флаг picture ложный — проверки картинкой в строке нет. Определение неба ляжет в исходник уровня FMT-MIDDLE; блокер SKY-08 открыт.
- 01.12: по плану ворот (СЛОВО ВЛАДЕЛЬЦА 01.12) отвязано от SKY-08 (уходит в 6-after-pilot); на D1 yavin1b формат карты задаёт полноэкранную кубмапу/градиент неба.
- 01.12 (стык с SKY-10, docs/DF3/DF3-Hybrid-Biome-Horizons.md): заложить в секцию неба/биома формата карты FMT-03 расширяемый блок слоёв дальнего горизонта {texture, emissive, radius, heightOffset, parallaxFactor, fogDensityScale} и тип 3D skirt (на D1 yavin1b остаётся опциональным/пустым).
- 07.12: FMT-03 .dfw SKY_ chunk cubemap + 128x128x6 RGBA16F HDR gradient+sun cubemap (R_BuildGradientSkyCubemap) shared by sky/water/IBL, tr.dfwSkyShader, sunDir/sunColor propagation, df3migrate skyParms/q3map_sun extraction + remap textures/skies/stars -> texture/stars, fixed .dfw IBL cubemap assignment + removed dead pc_parse.cpp; migrate_test + sky_projection_test + smokedfwgeo PASS, commit 512c73cf
