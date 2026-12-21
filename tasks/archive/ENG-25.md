---
id: "ENG-25"
title: "Исправить исчезновение искр бластера (soft particles + 1px floor) и полный"
status: completed
effort: m
tags: ["eng"]
completed_at: 2026-12-21
---

## Задача
Исправить исчезновение искр бластера (soft particles + 1px floor) и полный паритет .efx -> .dfscript -> FxScheduler
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 21.12
- **Файл:** src/dffx/dffx_types.h, src/dffx/dffx_registry.h, src/dffx/dffx_parser.cpp, tools/migrate/efx_convert.cpp, src/game/common/cgame/FxScheduler.cpp, src/game/common/cgame/FxPrimitives.cpp, assets/shaders/glsl/fx_particle.vert, tests/dffx_parser_test.cpp

## Заметки
- 21.12: (1) Исправлено гашение искр, линий, хвостов и вспышек на стенах: добавлен dffx::ComputeSoftParticleDist() (отключает 32-юнитовый depth-fade для Line/Tail/OrientedParticle и мелких частиц <2.5u, масштабирует soft-fade дыма/огня по радиусу), 1px-пол ширины линий в fx_particle.vert и shaderRGBA[3]=255 без FX_USE_ALPHA в CParticle::UpdateAlpha. (2) Полный паритет efx_convert/dffx_parser/FxScheduler с оригинальным FxTemplate: acceleration, height, parms, min/max, useModel, impactKills, ghoul2Collision, ghoul2Decals, rgbComponentInterpolation, absoluteVel/Accel, lessAttenuation, авто-флаги impact/death/emit_fx, дефолт life=50ms, копирование mRadius/mHeight/mElasticity(CameraShake)/mAngle*/mMin/mMax/mTexCoordS. Пересобраны затронутые ретейл-.dfscript в data/{jo,ja}/effect (54 взрыва FX-20 сохранены, 100% эффектов валидны). Тест dffx_parser_test проверен red->green.
