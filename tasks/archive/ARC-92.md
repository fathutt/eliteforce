---
id: "ARC-92"
title: "Вынести в данные хардкоды карт, боссов и 7 путей GLA (hoth2/3, t2_wedge, DKothos)"
status: completed
effort: s
tags: ["arc"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Заменить флагами данных хардкоды имён карт (hoth2/hoth3 в g_client_ja.cpp, t2_wedge в bg_panimate/g_turret/wp_saber), босса DKothos (NPC_spawn/AI_Jedi) и 7 проверок GLA-путей в G_StandardHumanoid() (g_client.cpp:667-705)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/game/ja/sim/g_client_ja.cpp; src/game/common/sim/g_client.cpp; src/game/common/sim/NPC_spawn.cpp; src/game/common/sim/AI_Jedi.cpp
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#4). Перенести в df3migrate и данные игры/карты: 70 гардов PM_HasAnimation, jo_animsounds.cpp, дефолты Сил/мечей/пистолетов JO, хардкоды mapname/боссов (hoth2/hoth3, t2_wedge, DKothos, 7 путей GLA), алиасинг BSP-полей в G_Spawn и 50-полевой cvar playersave (заменить на CampaignState).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S после тройного дедупа — playersave в ARC-87, JO defaults/PM_HasAnimation/animsounds в MIG-18, G_Spawn алиасы в FMT-15.
- 17.12: Data-driven map flags (maps.*: override_torso/override_legs/no_wind_anim for hoth2/hoth3/t2_wedge), humanoid_skeletons list in game.dfscript (G_StandardHumanoid), and template/npcs/*.dfscript flags (heal_rosh/rosh_boss/dont_fire for DKothos/VKothos/rosh_dark) + AI_Jedi.cpp NPCAI_HEAL_ROSH scan. Exposed gi.GameDesc() on game_import_t and updated DF3-Game-Description-Keys.md + game_desc_test.
