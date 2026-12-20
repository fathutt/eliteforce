---
id: "CAM-05"
title: "Авто-фокус DoF на сущность/кость"
status: completed
tags: ["cam", "камера"]
completed_at: 2026-12-20
---

## Задача
Авто-фокус DoF на сущность/кость (camera_focus_ent в .dfscript VM + плавный rack-focus в s_camRuntime без правки формата сейва)
- **Источник:** Штурм 20.12.2026 (агентский комбайн + DoF/квиксейвы)
- **Файл:** src/game/common/cgame/cam_spline.{h,cpp}; src/game/common/cgame/cg_camera.{h,cpp}; src/game/common/script/script_vm.{h,cpp}; src/game/common/script/game_script.{h,cpp}; src/game/common/sim/df3_script_camera.cpp; tests/cam_spline_test.cpp
- **Источник кода:** ours

## Заметки
- 20.12: Добавлен builtin camera_focus_ent в .dfscript VM (script_vm.{h,cpp}, game_script.{h,cpp}, df3_script_camera.cpp) и авто-фокус DoF по сущности/кости с dt-независимым rack-focus (EvalFocusDistanceDamped в cam_spline.h, рантайм-трекинг в s_camRuntime без правки camera_t и DF3_SAVE_FORMAT_VERSION=47). Покрыто cam_spline_test и dfscript_vm_test, гейт 8/8 PASS.
