---
id: "GAME-01"
title: "Шаг 1 зачистки 255k LOC SDK 2003 года (src/game/fgame/)"
status: pending
effort: l
tags: ["game", "игровая-логика-(fgame)"]
phase: "m08-light-release"
---

## Задача
Шаг 1 зачистки 255k LOC SDK 2003 года (src/game/fgame/): снос остатков MP/BotLib (botmenudef, multiplayerArena/Item/Team, 201 заглушка multiplayerManager), финальный снос мёртвого кода 64x64 PathManager/MapCell, снятие /W0 на MSVC и сокращение 29 -Wno-* на Clang с включением реальных проверок (-Wreturn-type, -Wformat, -Wuninitialized)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «расскажи подробнее про 255k LOC игровой логики и сюжетный SDK 2003 года. я за то, чтобы их разобрать и привести в порядок»; «ок - сделаем так для начала»
