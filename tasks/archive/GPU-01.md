---
id: "GPU-01"
title: "GPU Particle System: Emit/Simulate/CullSort CS + DrawIndirect"
status: cancelled
effort: xl
tags: ["gpu", "частицы"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
GPU Particle System: Emit/Simulate/CullSort CS + DrawIndirect
- **§:** ф7
- **Источник:** роадмап §5.3
- **Источник кода:** ПРОВЕРЕНО: zeux/niagara (MIT) даёт indirect и compaction. Эмиттер и кривые — наши

## Заметки
- 1200 частиц -> 100k+. Каждый CEffect держит refEntity_t inline и аллоцируется отдельным new
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/FxPrimitives.h:31 "#define MAX_EFFECTS 1200" и :135 "refEntity_t mRefEnt;" внутри "class CEffect" (FxPrimitives.h:117); games/ja/cgame/FxUtil.cpp:420 "CParticle *fx = new CParticle;". Ни compute-эмиттера, ни DrawIndirect в code/rd-vulkan нет — единственный .comp это normalmap.comp.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: MAX_EFFECTS 1200, CEffect держит refEntity_t, по new на примитив; compute-эмиттера и DrawIndirect нет. Коммит 4b093df9 — ревизия XL.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «1. снимаем обе»): compute-система частиц на 100k+ — AAA-оверкилл (медиана .efx = 5 частиц, p95 = 26–30) и противоречит общей CPU-библиотеке dffx (FX-15). Заменена на FX-16 (SoA-пул 8k–16k с запасом на рост детализации) + FX-17 (Vulkan instancing через SSBO). Возвращаться к compute только при реальном упирании GPU-профиля после детализации контента.
