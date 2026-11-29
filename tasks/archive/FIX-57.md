---
id: "FIX-57"
title: "items.dat: IT_Tag не знал шесть оружий Академии"
status: completed
effort: s
tags: ["fix", "игра"]
---

## Задача
items.dat: IT_Tag не знал шесть оружий Академии — каждая ретейловая карта Академии останавливалась на «Couldn't find item for weapon 13»
- **Источник:** заход 23–24.09
- **Файл:** src/game/common/game/g_itemLoad.cpp

## Заметки
- СДЕЛАНО 23.09, коммит 20b19f7e. Подробности — в сообщении коммита и в DF-Shared-Bench-Time.md (раздел DF3) для строк стенда.
