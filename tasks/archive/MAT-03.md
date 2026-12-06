---
id: "MAT-03"
title: "База PBR-материалов .mat вместо суффиксов"
status: completed
effort: l
tags: ["mat", "рендер"]
phase: "3 Данные"
completed_at: 2026-12-06
---

## Задача
Явные PBR-поля в .dfm вместо суффиксов текстур (_n/_rmo) в tr_shader.cpp
- **Источник:** Опись Q2RTX 08.09
- **Источник кода:** ПРОВЕРЕНО: NVIDIA/Q2RTX material.c + material.h, 1428 строк, GPLv2+
- **Эпик: разбор:** база материалов; -> 4 Рендер?

## Заметки
- 1428 строк, GPLv2+, ноль трассировки и ноль G-буфера. Ключевое - не структура, а цикл: mat save пишет обратно только то, чего ещё нет в описании. Закрывает AST-10.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. git grep '"mat"|mat_save|MaterialDB' по code games — 0 совпадений; материалы по-прежнему по суффиксам: tr_shader.cpp:5698 «The renderer looks for <albedo>_n, <albedo>_rmo and six other suffixes next to».
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность низкая. ОСНОВАНИЕ: Сверка 13.09: базы материалов нет, материалы по суффиксам (tr_shader.cpp); суффиксы к ретейловым именам уже отвергнуты (MAT-2 снято), так что база материалов нужна. Проверить против FMT-MIDDLE (22.09): если материал станет общим форматом трёх проектов, он проектируется от DF2, а не переносом Q2RTX .mat.
- 30.11 (REG-CLEAN): СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да». Решено: сузить до явных PBR-полей в принятом .dfm (без второго формата .mat из Q2RTX).
- 01.12: записка DF2 from-df2-30-11.md — держать общую двухстрочную шапку @version 1 / @kind dfm (как в DF2 9db8eb2d).
- 06.12, commit a4033491 (СЛОВО ВЛАДЕЛЬЦА 06.12): добавлен zero-dep парсер/валидатор src/asset/dfm.{h,cpp} (+ tests/dfm_test.cpp) со строгой двухстрочной шапкой @version 1 / @kind dfm (DF2 9db8eb2d), громким отказом на legacy dfm 1 / неверную версию/kind, явными PBR-полями (normal, normal_height, orm, rmo, orms, rmos, moxr, mosr, specular, albedo, normal_scale, specular_scale, roughness, parallax_depth/bias, specular_reflectance/exponent) как внутри stage..end, так и на верхнем уровне, и предупреждением + пропуском незнакомых слов (FMT-MIDDLE). Полностью удалён суффиксный поиск FindStagePhysicalMaps() в tr_shader.cpp; сохранено RequireBothMaterialMaps() (AST-18); починен баг затирания token в ParseStage для normalHeightMap/rmosMap/mosrMap/ormsMap. Полосы smokesuffixmap (явный .dfm) и smokesuffixnone (суффиксы без .dfm не подхватываются) зелёные.
