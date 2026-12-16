---
id: "MDL-16"
title: "Сделать ретаргетер клипов со старого _humanoid на новый скелет в Blender"
status: completed
effort: m
tags: ["mdl"]
phase: "m07-physics-play"
completed_at: 2026-12-16
---

## Задача
Сделать ретаргетер клипов со старого _humanoid на новый скелет в Blender
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 13.12: «сначала единый новый скелет гуманоида (с пальцами и лицевыми костями), потом ретаргетинг старых клипов в Blender»
- **Файл:** tools/convert/; tools/blender_bridge.py
- **Источник кода:** ours

## Заметки
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): headless Blender пайплайн пакетного ретаргетинга существующих клипов анимаций JA+JO со старого ретейл-скелета _humanoid на единый новый скелет MDL-15 с сохранением длин/событий/рут-моушена и экспортом в .clips/*.dfo (без ломания геймплейных таймингов боя).
- 16.12: блокер MDL-15 закрыт — готова спека skeleton_spec.json (с legacy_retarget_map) и мастер-риг df3_humanoid.blend для пакетного ретаргетинга клипов.
- 16.12: сделан headless Blender 5.2 пакетный ретаргетер tools/rig/retarget_df3_clips.py (и сабкоманда retarget-clips в tools/blender_bridge.py); перенесены все 2265 клипов JA+JO (1568 shared + 697 per-map, 128206 кадров, 44.8s, 0 ошибок) на 99-костный df3_humanoid с сохранением fps/frames/loopFrame/kClipBackwards/root motion, 0.00 deg ошибки оси WeaponHand_R и привязкой стоп к полу; проверено side-by-side рендерами и ASan тестом dfo_humanoid_rig_test.
