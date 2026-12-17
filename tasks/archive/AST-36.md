---
id: "AST-36"
title: "Добавить df3convert textures (.png -> .ktx2) на ispc_texcomp"
status: completed
effort: m
tags: ["ast", "ассеты"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Добавить инкрементальную подкоманду df3convert textures (data/**/*.png -> .ktx2 рядом с .png: BC7 sRGB цвет, BC5 нормали, BC4/BC7 ORM, UI без сжатия) на встроенном MIT-кодере ispc_texcomp
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** tools/convert/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «8. берём встроенный MIT-кодер»): срез 3/3 разбиения AST-14, согласован с DF2 PIPE-45.
- 17.12: добавлены df3convert texture/textures (.png -> .ktx2) на вендорном MIT bc7enc_rdo (BC7 sRGB/UNORM, BC5 normal, BC4 mask, RGBA8 UI, инкрементальный обход, --jobs, атомарная запись); тест texture_compile_test RED->GREEN.
