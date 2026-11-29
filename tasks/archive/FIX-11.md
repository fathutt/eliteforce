---
id: "FIX-11"
title: "Внешние сущности карты mapentities/<map>.eent"
status: cancelled
effort: s
tags: ["fix", "инструменты"]
---

## Задача
Внешние сущности карты mapentities/<map>.eent
- **§:** 8.1
- **Источник:** JAEnhanced / находка 33
- **Пачка/находка:** JAEnhanced · находка 33 · взять, инструмент проверки
- **Источник кода:** СНЯТО 08.09: внешние сущности mapentities/<map>.eent — это тот же слой оверрайда, что снят вместе с MAP-1. Карты наши, оверрайдить нечего

## Заметки
- Инструмент проверки: свой триггер на ретейл-карту без пересборки BSP
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/game/g_main.cpp:930-931 — "// parse the key/value pairs and spawn gentities / G_SpawnEntitiesFromString( entities );" — сущности по-прежнему приходят только из entity-лампы BSP; grep по ".eent"/"mapentities" по всему дереву не даёт ни одного попадания.
