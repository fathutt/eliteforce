---
id: "MDL-15"
title: "Спроектировать единый новый скелет гуманоида (пальцы, лицо, .dfo 2.0)"
status: completed
effort: m
tags: ["mdl"]
phase: "m07-physics-play"
completed_at: 2026-12-16
---

## Задача
Спроектировать единый новый скелет гуманоида (пальцы, лицо, .dfo 2.0)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 13.12: «сначала единый новый скелет гуманоида (с пальцами и лицевыми костями), потом ретаргетинг старых клипов в Blender»
- **Файл:** data/shared/model/; tools/blender_bridge.py
- **Источник кода:** ours

## Заметки
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): утвердить каноническую иерархию костей, оси, имена и референсную T/A-позу единого гуманоидного рига DF3 (руки с пальцами, лицевые кости под виземы/эмоции MDL-1, лимиты рэгдолла PHY-04, болты оружия/сабли) в Blender и экспортировать базовый .dfo 2.0.
- 16.12 (СЛОВО ВЛАДЕЛЬЦА 16.12: вариант 2 с нуля, A-поза, пока без морфтаргетов + задел MDL-17): спроектирован чистый 99-костный скелет df3_humanoid (37 лицевых костей под FaceRoot, 30 пальцев, 6 twist-костей, WeaponHand_L/R, 46 Empty-болтов без 1-треугольных мешей, identity model_root/Motion, kSkelCanonicalAxes без legacy +90 deg Z, 16-капсульный ragdoll.json на 80 кг, зарезервирован MRPH). Генератор tools/rig/build_df3_humanoid.py + спека docs/DF3/DF3-Humanoid-Skeleton.md + артефакты data/shared/model/players/df3_humanoid/{df3_humanoid.blend,df3_humanoid.glb,model.dfo,skeleton_spec.json,ragdoll.json} + юнит-тест dfo_humanoid_rig_test.
