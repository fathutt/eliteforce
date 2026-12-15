---
id: "CAM-04"
title: "BUG-2: перенести оптический DoF камеры из архивных cvars r_dof* в refdef_t и"
status: completed
tags: ["cam"]
completed_at: 2026-12-15
---

## Задача
BUG-2: перенести оптический DoF камеры из архивных cvars r_dof* в refdef_t и смягчить кривую CoC (thin-lens + резкая зона)
- **Источник:** art-to-engine-bugs.md (BUG-2, P0) + СЛОВО ВЛАДЕЛЬЦА 15.12
- **Файл:** src/render/common/tr_types.h, src/render/vulkan/{tr_local.h,tr_init.cpp,tr_scene.cpp,vk_bloom.cpp}, src/game/common/cgame/cg_camera.cpp, assets/shaders/glsl/{dof_coc.frag,dof_composite.frag}

## Заметки
- 15.12: BUG-2 закрыт — оптические параметры DoF перенесены в refdef_t/trRefdef_t, cg_camera больше не трогает cvars и config.cfg, глобальные архивные r_dofFocusDist/Range/Aperture/MaxBlur удалены, r_dof (default 1) — только пользовательский тумблер. В dof_coc.frag и dof_composite.frag добавлен thin-lens CoC с явной резкой зоной +-focusRange/2 и мягким спадом на среднем плане (покрыт TestOpticalDofCoC). Гейт policy/release/tests(84/84)/smoke/smokejo зелёный.
