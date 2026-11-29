---
id: "PBR-03"
title: "Резолв между сценой и интерфейсом ЛИБО два вложения"
status: completed
effort: m
tags: ["pbr"]
---

## Задача
Резолв между сценой и интерфейсом ЛИБО два вложения
- **§:** 28
- **Блокер:** PBR-02
- **Источник:** решение

## Заметки
- Тонмаппинг в gamma.frag прошёлся бы и по меню
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Задача решена третьим способом — не резолвом и не двумя вложениями, а собственным render pass-ом между сценой и 2D, поэтому меню кривая не задевает. Плюс скриншоты снимаются после неё. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_bloom.cpp:475 `qboolean vk_tonemap( void )` — отдельный проход в свою цель и обратный блендинг в цветовой буфер (vk_bloom.cpp:502-513), запускается по завершении сцены и до интерфейса (`if ( backEnd.doneTonemap
- !backEnd.doneSurfaces ) return qfalse;` :492; вызовы tr_backend.cpp:1249 и vk_frame.cpp:2054); tonemap.frag:35-40 «It runs HERE and not in gamma.frag ... a curve at the final blit would dull the head-up display along with the sky».
