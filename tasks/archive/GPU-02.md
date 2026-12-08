---
id: "GPU-02"
title: "Кривые размера/цвета/альфы/вращения в 1D-LUT"
status: cancelled
effort: m
tags: ["gpu", "частицы"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
Кривые размера/цвета/альфы/вращения в 1D-LUT
- **§:** ф7
- **Источник:** роадмап §5.3
- **Источник кода:** ПРОВЕРЕНО 08.09: Godot Engine (MIT), particles.glsl и particles_storage.cpp — кривые параметров частиц штатные

## Заметки
- Пять типов кривых по ~70 строк switch с sin/cos на частицу
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/FxPrimitives.cpp:235-238 "UpdateSize(); UpdateRGB(); UpdateAlpha(); UpdateRotation();" внутри CParticle::Update; games/ja/cgame/FxPrimitives.h:37-41 пять флагов FX_LINEAR/FX_RAND/FX_NONLINEAR/FX_WAVE/FX_CLAMP; games/ja/cgame/FxPrimitives.cpp:397 "perc1 = perc1 * (float)cos( (theFxHelper.mTime - mTimeStart) * mSizeParm );" (UpdateSize 361-432, ~72 строки); те же ветки в UpdateRGB:474 и UpdateAlpha:553.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: пять типов кривых switch-ами в UpdateSize/RGB/Alpha/Rotation (FxPrimitives сведён ARC-60 в src/game/common/cgame). Блокер GPU-01.
- 08.12: GPU-01 снята; блокер переведён на FX-16 (SoA-пул частиц в dffx, куда можно влить 1D-LUT кривых).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): хвост отменённого GPU-01; для CPU SoA-пула FX-16 1D-LUT не нужен, унификация кривых (EvalCurve) перенесена в FX-16.
