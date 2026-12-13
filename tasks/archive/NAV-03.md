---
id: "NAV-03"
title: "Генерировать навмеш .dfnav из dfw::ColMesh в df3convert"
status: completed
effort: m
tags: ["nav", "навигация"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Добавить офлайн-генерацию навмеша .dfnav (Recast) из dfw::ColMesh в df3convert с проверкой на yavin1b.dfw и тестом в ctest
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** tools/convert/, tests/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 2/3 разбиения NAV-01.
- 13.12: добавлен офлайн-генератор Recast навмеша tools/convert/nav_build.{h,cpp} из dfw::ColMesh (CW->CCW) и твёрдых dfw::ColBrush world model 0 (MONSTERCLIP/BOTCLIP как непроходимые препятствия) + CLI df3convert nav / --nav-out; сгенерирован data/ja/level/yavin1b.dfnav (11652 браша + 26 colMesh -> 462 тайла, 5087 полигонов, 982 КБ за 1.53с); добавлен тест nav_build_test (9/9 ASan/UBSan, мутация CW->CCW rc=1); commit b890d906.

## Итог
- Реализован офлайн-генератор Recast `.dfnav` в `tools/convert/nav_build.{h,cpp}` из `dfw::ColMesh` и твёрдых `dfw::ColBrush` world model 0 (`df3convert nav` и `--nav-out`), добавлен тест `nav_build_test` (`9/9`, мутация CW->CCW `rc=1`).
- Сгенерирован `data/ja/level/yavin1b.dfnav` (`462` тайла, `5 087` полигонов, `982 КБ`, `1.53 с`). Коммит: `b890d906`.
