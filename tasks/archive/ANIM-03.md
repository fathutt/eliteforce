---
id: "ANIM-03"
title: "Foot IK для NPC: 2-костный аналитический IK"
status: completed
effort: m
tags: ["anim", "анимация-/-ik"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Foot IK для NPC: 2-костный аналитический IK (Thigh -> Calf -> Foot + опускание Pelvis + наклон стопы по нормали поверхности через WorldCollision) с плавным блендингом веса по фазе опоры стопы и защитой от гиперэкстензии
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «а, еще нужно приделать Foot IK - у npc ступни не гнутся»

## Заметки
- 28.12: аналитический 2-bone Foot IK (SolveTwoBoneFootIK) для Bip01/Mixamo/EF1 с опусканием pelvis, плавным stanceWeight на шаге, наклоном стопы по нормали пола (до 35 град.) и зондированием пола под стопами живых NPC в EvaluateEntityPose (<1400u); проверено TestAnim03TwoBoneFootIkAndSlopeTilt (ASan/UBSan), commit b251b292.
