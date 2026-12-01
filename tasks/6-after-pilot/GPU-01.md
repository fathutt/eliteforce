---
id: "GPU-01"
title: "GPU Particle System: Emit/Simulate/CullSort CS + DrawIndirect"
status: pending
effort: xl
tags: ["gpu", "частицы"]
dependencies: ["MIG-06", "RG-05"]
phase: "4 Рендер"
---

## Задача
GPU Particle System: Emit/Simulate/CullSort CS + DrawIndirect
- **§:** ф7
- **Блокер:** RG-05,MIG-06
- **Источник:** роадмап §5.3
- **Источник кода:** ПРОВЕРЕНО: zeux/niagara (MIT) даёт indirect и compaction. Эмиттер и кривые — наши

## Заметки
- 1200 частиц -> 100k+. Каждый CEffect держит refEntity_t inline и аллоцируется отдельным new
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/FxPrimitives.h:31 "#define MAX_EFFECTS 1200" и :135 "refEntity_t mRefEnt;" внутри "class CEffect" (FxPrimitives.h:117); games/ja/cgame/FxUtil.cpp:420 "CParticle *fx = new CParticle;". Ни compute-эмиттера, ни DrawIndirect в code/rd-vulkan нет — единственный .comp это normalmap.comp.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: MAX_EFFECTS 1200, CEffect держит refEntity_t, по new на примитив; compute-эмиттера и DrawIndirect нет. Коммит 4b093df9 — ревизия XL.
