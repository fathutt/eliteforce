---
id: "PBR-08"
title: "Multiscatter GGX energy compensation (Fdez-Aguera)"
status: completed
effort: s
tags: ["pbr"]
phase: "4 Рендер"
completed_at: 2026-12-07
---

## Задача
Multiscatter GGX energy compensation (Fdez-Aguera)
- **§:** ф8
- **Источник:** роадмап §7

## Заметки
- ~50 строк
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/common/pbr.glsl:91-99 "vec3 CalcSpecular(...) { vec3 F = F_Schlick(specular, VH); float D = D_GGX(NH, roughness); float V = V_SmithJointApprox(roughness, NE, NL); return D * F * V; }" - однократное рассеяние без компенсации энергии; grep по multiscatter/EnergyCompensation по всем шейдерам пуст.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Сверка 27.08: CalcSpecular без компенсации энергии (pbr.glsl, теперь assets/shaders/glsl/common/pbr.glsl); задача мелкая и решениям не противоречит.
- 07.12: 3aeebe6b: выровнена шероховатость direct GGX (alpha = roughness^2, как в brdflut.frag) и добавлена компенсация многократного рассеяния Fdez-Aguera (direct specular и IBL по brdflut_texture).
