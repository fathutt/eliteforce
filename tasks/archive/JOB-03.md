---
id: "JOB-03"
title: "▲ Расшить ragdoll-блокеры под многопоточность"
status: cancelled
effort: l
tags: ["job", "ghoul2"]
cancelled_at: 2026-09-08
---

## Задача
▲ Расшить ragdoll-блокеры под многопоточность
- **§:** ф3
- **Источник:** роадмап §4
- **Источник кода:** ПОГЛОЩЕНА 08.09: рэгдолльные блокеры многопоточности исчезают вместе с рэгдоллами Ghoul2 — они переезжают в Jolt (PHY-04), у которого своя модель потоков

## Заметки
- static ragBones[256]/ragEffectors[256]/numRags в G2_bones.cpp; ri.SV_Trace из рендерера; глобал HackadelicOnClient
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/ghoul2/G2_bones.cpp:1323 `static mdxaBone_t ragBones[MAX_BONES_RAG];`, :1324 `static SRagEffector ragEffectors[MAX_BONES_RAG];`, :1328 `static int numRags;`; code/ghoul2/G2_bones.cpp:2620 `SV_Trace( results, start, mins, maxs, end, ENTITYNUM_NONE, contentmask, G2_NOCOLLIDE, 0 );`; code/rd-vulkan/tr_ghoul2.cpp:131 `bool HackadelicOnClient=false; // means this is a render traversal`
- 08.09 ПЕРЕОЦЕНКА — ПОВЫСИТЬ: Идёт в паре с PHY-04.
