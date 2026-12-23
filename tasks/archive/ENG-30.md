---
id: "ENG-30"
title: "Fix space jump spam, DFO UV1 face streaks, dynamic brush lightgrid, waterfall"
status: completed
tags: ["eng", "render/sim"]
completed_at: 2026-12-24
---

## Задача
Fix space jump spam, DFO UV1 face streaks, dynamic brush lightgrid, waterfall chute direction, and unified Yavin night sky

## Заметки
- 24.12: Починены 5 инженерных багов на Yavin/движке: (1) спам прыжка при удержании Space при pmove_fixed=1 (bg_pmove_substep.h + bg_pmove.cpp, pmove_jump_held_test red->green); (2) чёрные вертикальные полосы на лице jedi_tf и 2-stage DFO (DfoFillVboAttributeOffsets в tr_dfo_vbo_pack.h + tr_dfo.cpp, dfo_vbo_pack_test red->green); (3) пересвет падающих деревьев и динамических bmodels без kAttrColor (DfwResolveClusterLightmap в tr_dfw_vbo_pack.h + tr_dfw.cpp, dfw_vbo_pack_test red->green); (4) направление наклонных водопадов (liquid_frag.tmpl порог abs(N.z)<0.85 + waterfall.dfm liquid: fall); (5) единая ночь Явина без шва и листвы в небе (skycube.frag ночные облака + звёзды; yavin.dfw ночной SKY_, убраны 3 дубля misc_skyportal и skies/yavin; ground_vista_night.dfm притемнён). ctest 156/156, гейт policy/release/tests/smoke/smokejo/smokewater/smokewaterfall/smokewatersteep/smokeskyclouds/smokepbrchar PASS.
