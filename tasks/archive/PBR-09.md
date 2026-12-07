---
id: "PBR-09"
title: "Diff_Burley (Disney 2012) - написан у соседей, не вызывается"
status: completed
effort: s
tags: ["pbr"]
phase: "4 Рендер"
completed_at: 2026-12-07
---

## Задача
Diff_Burley (Disney 2012) - написан у соседей, не вызывается
- **§:** ф8
- **Источник:** роадмап §7

## Заметки
- Час работы
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: grep по "Burley" во всём дереве (*.cpp, *.h, *.glsl, *.tmpl, *.frag) не даёт ни одного попадания; диффуз остался чисто ламбертовым - code/rd-vulkan/shaders/glsl/common/pbr.glsl:10-13 "vec3 Diffuse_Lambert(in vec3 DiffuseColor) { return DiffuseColor * (1.0 / M_PI); }" и :32-36 CalcDiffuse, который ничего кроме него не зовёт.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Сверка 27.08: Burley нигде нет, диффуз чисто ламбертов; задача мелкая, решениям не противоречит (согласовать с PBR-56 — обе меняют CalcDiffuse).
- 07.12: 3aeebe6b: Diffuse_Burley (Disney 2012) в pbr.glsl с NaN-безопасным Pow5(max(1-x,0)), исправлен пропущенный 1/pi в CalcDynamicLightContribution (солнце и dlight перестали быть в pi раз ярче), проверено на smokephysshaded/smokesun/smokeshadowmap.
