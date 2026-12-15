---
id: "SHD-06"
title: "Убрать три старые техники (cg_shadows 1/2/3, tr_shadows.cpp)"
status: completed
effort: s
tags: ["shd", "тени"]
phase: "m05-render-core"
completed_at: 2026-12-16
---

## Задача
Убрать три старые техники (cg_shadows 1/2/3, tr_shadows.cpp)
- **§:** тени
- **Источник:** решение
- **Источник кода:** ⚠ РАСХОЖДЕНИЕ ДОКУМЕНТОВ И РЕЕСТРА 08.09: claude/Where-We-Are.md утверждает «Тени СДЕЛАНЫ целиком (SHD-01..SHD-06)», а в реестре SHD-06 открыта. Registry-Audit.md уже фиксировал этот класс расхождений. ПЕРЕД РАБОТОЙ проверить по коду, а не по документу
- **Эпик: разбор:** снос трёх старых техник теней; -> 1 Фундамент?

## Заметки
- Замена УБИРАЕТ машинерию, а не добавляет четвёртую
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Две из трёх техник (стенсильные объёмы, cg_shadows 2 и 3) уже удалены, cvar заклампен в 0..1. Осталась третья - блоб cg_shadows 1 - и файл tr_shadows.cpp как заметка плюс deformVertexes projectionShadow; по комментарию tr_shadows.cpp:53-58 блоб держат до SHD-12. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_shadows.cpp:34-35 "cg_shadows 2 and cg_shadows 3 were the two ways in, and both are gone."; code/rd-vulkan/tr_init.cpp:1504 "{ &r_shadows, \"cg_shadows\", \"1\", CVAR_NONE, \"the blob shadow under characters; read by nothing in this build...\", 0, 1, qtrue }"; но tr_shadows.cpp жив (112 строк) ради RB_ProjectionShadowDeform (tr_shade_calc.cpp:710) и блоб остался в games/ja/cgame/cg_players.cpp:3601 "if ( cg_shadows.integer == 1 )".
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Две из трёх техник удалены (b9cb9fac, 21.08), расхождение с документом закрыто DOC-04; остаток — блоб cg_shadows 1, который по tr_shadows.cpp ждёт SHD-12, и RB_ProjectionShadowDeform; блокер SHD-04 закрыт и ничего не держит. ПРАВКА: частично, блокер SHD-12: «Убрать блоб cg_shadows 1 (src/game/ja/cgame/cg_players.cpp), когда его заменит тень по светосетке (SHD-12); судьбу deformVertexes projectionShadow и src/render/vulkan/tr_shadows.cpp решать по CUT-CONTENT».
- БЛОКЕР 24.09: было «SHD-04», стало «SHD-12» — ревью 23.09
- 08.12: разблокирована снятием SHD-12 (Q3 lightgrid shadow hack).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): влита MIG-09 — вместе с CG_PlayerShadow убрать 4-строчный баг if (!cg_shadows.integer) в CG_PlayerSplash (cg_players.cpp:4087) и сам cvar cg_shadows из cgame.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач): «да»): подтверждён полный снос CG_PlayerShadow, cg_ents.cpp:449 (турели), cl_ui.cpp:149 (cg_shadows), tr_shadows.cpp, GPU-ветки DEFORM_PROJECTION_SHADOW (deform.glsl:88, vk_shade_geometry.cpp:2914, 0 использований) и устаревшего лейна smokeshadow.
- 15.12: полностью удалены блоб-тени CG_PlayerShadow/_PlayerShadow, тень под турелью (cg_ents.cpp), cvar cg_shadows и r_shadowRange (cl_ui.cpp, cg_main.cpp, tr_init.cpp), tr_shadows.cpp, DEFORM_PROJECTION_SHADOW (CPU+deform.glsl), tr.projectionShadowShader и устаревший лейн smokeshadow; починен баг CG_PlayerSplash (MIG-09). Проверено release+san и гейтом policy/tests/smoke/smokejo/smokeshadowmap/smokedeform/smokereference.
