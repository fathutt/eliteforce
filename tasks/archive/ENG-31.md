---
id: "ENG-31"
title: "Monolithic 3D capsule lightsaber blade and modernized rain with splashes, water"
status: completed
tags: ["eng", "render/fx"]
completed_at: 2026-12-24
---

## Задача
Monolithic 3D capsule lightsaber blade and modernized rain with splashes, water ripples, and saber steam/sizzle

## Заметки
- 24.12: (1) Световой меч переведён на единую бесшовную 3D-капсулу (tr_saber.h BuildCapsuleMesh + ComputeBladeRadii, saber_core_pipeline непрозрачный с depthWrite + saber_pipeline аддитивный, saber.vert/frag, tr_surface.cpp) — непрозрачное белое ядро, тонкий ореол, круглый с торца, без отдельного наконечника (saber_render_test red->green); (2) Модернизирован дождь (tr_weather_roof.h, tr_WorldEffects.cpp, fx_particle.frag, tr_engine_api.h CM_BoxTrace) — процедурные тонкие наклонные струи с near-fade (<26u), подсветкой от сцены/dlights/меча, всплесками на земле и воде, волнами RE_AddWaterRipple, испарением (пар + искры шипения) на зажжённом клинке (weather_roof_test red->green). ctest 156/156, гейт policy/release/tests/smoke/smokejo/smokeweather PASS.
