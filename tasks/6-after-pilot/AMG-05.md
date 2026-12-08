---
id: "AMG-05"
title: "Смигрировать и собрать оставшиеся 58 SP-карт JO/JA в data/"
status: pending
effort: l
tags: ["amg", "ассеты"]
phase: "3 Данные"
dependencies: ["FMT-15", "PIL-04"]
---

## Задача
Пакетная миграция и компиляция оставшихся 58 одиночных карт JO/JA (df3migrate bsp -> df3convert level -> df3bake) в data/{jo,ja}/{level,light}/
- **Блокер:** PIL-04, FMT-15
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** tools/migrate/, tools/convert/, data/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «2. снимаем и закрываем с выносом»): выделено при закрытии зонтика AMG-01; пока собрана только ja/level/yavin1b.dfw.
