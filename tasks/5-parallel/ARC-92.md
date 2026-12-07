---
id: "ARC-92"
title: "Вынести хардкоды карт, JO-данных (PM_HasAnimation) и G_Spawn алиасов в данные"
status: pending
effort: m
tags: ["arc"]
phase: "7 Геймплей"
---

## Задача
Вынести хардкоды карт, JO-данных (PM_HasAnimation) и G_Spawn алиасов в данные
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/game/common/sim/g_spawn.cpp, src/game/jo/sim/g_game_hooks.h, src/game/common/sim/
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#4). Перенести в df3migrate и данные игры/карты: 70 гардов PM_HasAnimation, jo_animsounds.cpp, дефолты Сил/мечей/пистолетов JO, хардкоды mapname/боссов (hoth2/hoth3, t2_wedge, DKothos, 7 путей GLA), алиасинг BSP-полей в G_Spawn и 50-полевой cvar playersave (заменить на CampaignState).
