---
id: "AST-36"
title: "Добавить df3convert textures (.png -> .ktx2) на ispc_texcomp"
status: pending
effort: m
tags: ["ast", "ассеты"]
phase: "m02-world-maps"
dependencies: ["AST-14"]
---

## Задача
Добавить инкрементальную подкоманду df3convert textures (data/**/*.png -> .ktx2 рядом с .png: BC7 sRGB цвет, BC5 нормали, BC4/BC7 ORM, UI без сжатия) на встроенном MIT-кодере ispc_texcomp
- **Блокер:** AST-14
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** tools/convert/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «8. берём встроенный MIT-кодер»): срез 3/3 разбиения AST-14, согласован с DF2 PIPE-45.
