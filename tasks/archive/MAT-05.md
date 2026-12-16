---
id: "MAT-05"
title: "Перевести .dfm на dfscript (@version 2) и прямой MaterialDef без ToShaderBody"
status: completed
effort: m
tags: ["mat", "материалы"]
phase: "m05-render-core"
completed_at: 2026-12-16
---

## Задача
Перевести материалы .dfm на компактный синтаксис общего парсера src/core/dfscript.{h,cpp} (@version 2 / @kind dfm, с поддержкой @include и @extend %base) с прямой загрузкой в MaterialDef и единой линейной ORM-раскладкой; снести отдельный парсер и транспилятор ToShaderBody (src/asset/dfm.{h,cpp}), убрать CPU-перепаковку R_BuildSDRSpecGlossImage и перегнать .dfm в data/ скриптом
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/core/dfscript.h; src/asset/dfm.cpp; src/render/vulkan/tr_shader.cpp; src/render/vulkan/vk_image.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/2 разбиения MAT-04.
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): «предлагаю переписать .dfm во что-то более компактное, как у kotor (только на dfscript вместо json)» -> «да, класс - дописывай». Зашито прямо в MAT-05 (расширение .dfm сохраняем, общий парсер dfscript даёт @include/@extend и убирает ~1.3k LOC отдельного кодека dfm.{h,cpp}); записки соседям temp/df{1,2}/from-df3-13-12.md оставлены.
- 14.12 (плейтест PIL-04): при переводе .dfm на MaterialDef/чистый PBR учесть конвертацию sRGB->linear для старых rgb const (как в common/dark_dust.dfm, где 0.141 sRGB в линейном свете превратилось в 41% серый блок).
- 15.12 (5991e9cc): первая половина сделана (.dfm переведены на компактный dfscript v2, кастомный парсер снесён); остались прямой MaterialDef без ToShaderBody и уборка R_BuildSDRSpecGlossImage.
- 16.12: полный перевод .dfm на dfscript @version 2 (@kind dfm, @include + @extend %base) и прямой MaterialDef в рендере (tr_shader.cpp) и бейкере (df3_adapter.cpp). Снесены кастомный парсер .dfm и ToShaderBody(), убраны R_BuildSDRSpecGlossImage/PHYS_SPECGLOSS, ORM переведён на асинхронный R_FindImageFile + Vulkan swizzle, починен hot-reload Liquid/Glass/Sss. Перегнаны все 3 731 .dfm в data/ (PIL-04 sRGB->linear на 136 3D rgb const) + 5 .dfm в репо; 3 736/3 736 парсятся без ошибок и предупреждений.
