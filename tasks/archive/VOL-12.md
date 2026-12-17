---
id: "VOL-12"
title: "Сделать спрайтовый HDR-огонь (flipbook, эрозия, bloom) в шейдере FX-17"
status: completed
effort: s
tags: ["vol", "эффекты"]
phase: "m06-fx-atmo"
completed_at: 2026-12-17
---

## Задача
Реализовать спрайтовый HDR-огонь в шейдере частиц FX-17: flipbook, альфа-эрозия, UV-искажение, emissive >1.0 под bloom и soft particles (без 3D-симуляции огня)
- **§:** 43.4
- **Источник:** под вопросом
- **Источник кода:** КАНДИДАТ: Godot (MIT) — частицы с коллизией плюс объёмный туман. Огонь собирается из них, отдельной подсистемы нет ни у кого
- **Файл:** assets/shaders/glsl/

## Заметки
- Сначала спрайты с эрозией + soft particles: 80% за 5%
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Половина дешёвого первого шага («80% за 5%») уже сделана: мягкие частицы работают и по дальней, и по ближней плоскости. Осталась эрозия спрайтов и сама симуляция. ДОКАЗАТЕЛЬСТВО: soft particles из заметки уже в дереве и включены по умолчанию — tr_init.cpp:1372 `{ &r_softParticles, "r_softParticles", "1", CVAR_ARCHIVE_ND | CVAR_LATCH,` и shaders/glsl/gen_frag.tmpl:616-617 `soft = clamp( ( sceneZ - fragZ ) / u_global.softParticle.x, 0.0, 1.0 );`. Эрозии нет (grep erosion|erode — ноль совпадений), симуляции огня нет (grep fireSim|r_fire — ноль).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Частично: мягкие частицы сделаны (r_softParticles 1), эрозии спрайтов и симуляции нет; состояние «частично» это уже отражает.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): блокер VOL-11 снят; урезано до S «80% эффекта за 5% цены».
- 17.12: Sprite HDR fire implemented in fx_particle.frag (flipbook frame blending, scrolling 2D value-noise UV distortion, smoothstep alpha erosion with HDR ember rim >1.0 feeding CoD:AW bloom, per-particle soft distance) + CParticle/COrientedParticle/FxScheduler plumbing + VOL-12 unit tests in fx_batch_test (RED->GREEN).
