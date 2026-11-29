---
id: "LIM-10"
title: "Двадцать констант MAX_MAP_* в qfiles.h не читает НИКТО"
status: completed
effort: s
tags: ["lim", "лимиты"]
---

## Задача
Двадцать констант MAX_MAP_* в qfiles.h не читает НИКТО — это лимиты q3map2, а не движка
- **Источник:** аудит лимитов 06.09
- **Файл:** code/qcommon/qfiles.h
- **Пачка/находка:** аудит лимитов 06.09; claude/DF3-Retail-Limits-Measured.md §1

## Заметки
- СДЕЛАНО, коммит 89dc7643 «Twenty constants nobody reads, three of them smaller than the game», в main. Двадцать констант размечены измерением: ретейл ПРЕВЫШАЕТ MAX_MAP_ENTSTRING (290934 > 262144), MAX_MAP_PLANES (265730 > 131072) и MAX_MAP_BRUSHSIDES (192818 > 131072) - то есть это лимиты q3map2 и они давно не описывают ни игру, ни движок. [состояние в реестре было: «сделано 07.09»]
