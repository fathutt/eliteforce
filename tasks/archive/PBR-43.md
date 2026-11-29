---
id: "PBR-43"
title: "Солнце, часть 3 (L): каскадные тени - деление фрустума, квантование сдвига"
status: completed
effort: l
tags: ["pbr", "рендер"]
---

## Задача
Солнце, часть 3 (L): каскадные тени - деление фрустума, квантование сдвига против дрожания, проход по геометрии на каскад, фикстура с длинной тенью
- **Источник кода:** ПРОВЕРЕНО: ioquake3 code/renderergl2 (GPLv2), проверено 08.09 — те же каскады, что SHD-07

## Заметки
- СВЕРКА 13.09 по дереву 0c8fbe0: СДЕЛАНО целиком. tr_local.h:1147 float sunCascadeSplit[MAX_SUN_CASCADES + 1]; деление по лямбде и квантование сдвига против дрожания — tr_sun_shadow.h:228; проход на каскад — tr_backend.cpp:2218 RB_ShadowMapTile( &backEnd.viewParms.sunCascade[i]; выборка shadow.glsl:172; фикстура tests/sun_shadow_test.cpp; cvar-ы r_sunShadow* tr_init.cpp:1292-1330.
