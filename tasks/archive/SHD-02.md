---
id: "SHD-02"
title: "Заполнение: вид от источника, RB_SubmitDrawSurfs в depth-only"
status: completed
effort: m
tags: ["shd", "тени"]
---

## Задача
Заполнение: вид от источника, RB_SubmitDrawSurfs в depth-only
- **§:** тени
- **Блокер:** SHD-01
- **Источник:** решение

## Заметки
- Стадия 2
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Заполнение с точки зрения источника реализовано; сабмит идёт через RB_SubmitRenderPass в depth-prepass режиме (RB_SubmitDrawSurfs остался только для обычных видов, tr_backend.cpp:982/1019), но по сути стадия 2 закрыта. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_backend.cpp:1535 "static void RB_ShadowMapPass( dlight_t *dl )", далее 1611-1625: "backEnd.depthPrepass = qtrue;" ... "R_SetupShadowMatrices( dl->origin, face, dl->radius, lightView, lightProjection );" и "Com_Memcpy( backEnd.viewParms.projectionMatrix, lightProjection, 64 );"; вызов из RB_RenderDrawSurfList - tr_backend.cpp:1741 "RB_ShadowMapPass( dl );".
