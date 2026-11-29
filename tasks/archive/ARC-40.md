---
id: "ARC-40"
title: "ARC-03: wp_emplaced_gun.cpp не сводится из-за E-Web, которого у Изгоя нет"
status: completed
effort: m
tags: ["arc", "архитектура"]
---

## Задача
ARC-03: wp_emplaced_gun.cpp не сводится из-за E-Web, которого у Изгоя нет
- **Блокер:** ARC-03
- **Источник:** решение владельца 14.09
- **Файл:** games/{ja,jo}/game/wp_emplaced_gun.cpp

## Заметки
- РЕШЕНИЕ ВЛАДЕЛЬЦА 14.09: оставить ДВЕ КОПИИ, E-Web в Изгоя не тащить. ЧТО ТАКОЕ E-Web: переносная имперская станковая турель на треноге, сущность Академии emplaced_eweb. Спавн SP_emplaced_eweb в g_emplaced.cpp:416, зарегистрирована в g_spawn.cpp:858, use-функция eweb_use в g_emplaced.cpp:344. Модель models/map_objects/hoth/eweb_model.glm. По умолчанию health 250, боезапас 999, свои usescript/painscript/deathscript, спавнфлаги INACTIVE/FACING/INVULNERABLE/PLAYERUSE. АССЕТЫ УЖЕ ЛЕЖАТ В data/base: модель, eweb_bmerge_spec.jpg, звуки sound/weapons/eweb/ (aim, mount, dismount, fire, hitplayer, hitsurface), эффекты effects/eweb, скрипты scripts/hoth2/eweb.ibi и ewebtroop_death.ibi — то есть это уровень hoth2. У ИЗГОЯ НЕТ НИЧЕГО: ни сущности, ни use-функции, ни единого упоминания. ЗАЧЕМ ЭТО В wp_emplaced_gun.cpp: ОДНА ветка — Академия смотрит, не E-Web ли то, из чего стреляют, и если да, ставит снаряду alt_fire. Больше ничего. ОСТАЛЬНОЕ В ФАЙЛЕ СВЁЛОСЬ БЫ: академическая WP_FireTurboLaserMissile (орудие ТИЕ) компилируется у Изгоя — WP_TIE_FIGHTER есть в его енуме после ARC-12. ЕСЛИ КОГДА-НИБУДЬ БРАТЬ: переносить E-Web целиком (сущность + use-функция + поведение NPC + регистрация в спавн-таблице), ассеты для этого уже есть. Заглушку-енум владелец не выбрал и правильно: мёртвое имя в дереве — ровно то, что разгребали в RATL.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «сделана по факту», уверенность высокая. ОСНОВАНИЕ: Предмет строки — wp_emplaced_gun.cpp — сведён: решение владельца 15.09 «сводим к академии» (п.3) отменило решение 14.09 о двух копиях, коммит 9f2c4207 (ARC-83), файл теперь src/game/common/game/wp_emplaced_gun.cpp. Сама сущность E-Web у Изгоя — вид A (недостижимо в данных Изгоя), решения не требует. ПРАВКА: сделано 15.09, коммит 9f2c4207 (ARC-83).
