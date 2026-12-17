---
id: "NPC-04"
title: "Зажать g_spskill в [0,2] и убрать остаток «Jedi Master» (handicap 50) из g_svcmds"
status: completed
effort: xs
tags: ["npc", "геймплей"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
Громко зажать g_spskill в [0,2] на старте/загрузке/смене, убрать ветку «Jedi Master» (handicap==50) из Svcmd_Difficulty_f (g_svcmds.cpp:696,719), упростить всегда истинный g_spskill<3 (wp_saber.cpp:1402) и проверить SET_SKILL; UI уже 0-2 и веток g_spskill==3 нет
- **Источник:** Слово владельца 28.10
- **Пачка/находка:** сложность 28.10
- **Файл:** src/game/common/sim/g_main.cpp; src/game/common/sim/g_svcmds.cpp; src/game/common/sim/wp_saber.cpp

## Заметки
- СЛОВО ВЛАДЕЛЬЦА 28.10: «Заведи ещё строку на то, чтобы убрать четвертый уровень сложности у обеих игр». Сверка 28.10 (work/df3engine 8afca4db): g_spskill — 355 упоминаний в коде, больше всего NPC_combat (ja 45, jo 36), AI_Jedi (ja 28, jo 14), wp_saber (ja 20, jo 7), AI_Rancor 8, bg_pmove 6; cvar CVAR_ARCHIVE|CVAR_SAVEGAME (ja g_main.cpp:655, jo :591); выбор в меню — RmlUi (assets/rml не держит, строится в src/ui/rml/cl_rml.cpp). Карточке: ветки, работающие только при skill 3, удалить, поведение на 0–2 не меняется; сохранённое значение 3 (свои сейвы, конфиг) — громко зажать до 2; ретейловые скрипты/данные, читающие уровень сложности, — проверить. Лучше после сведения ARC-03 (одна копия NPC_combat/AI_Jedi/wp_saber).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до XS (факт-чек: g_spskill 3 в коде не существует, 0 веток, UI уже 0-2), снят закрытый блокер ARC-03.
- 17.12: добавлен G_ClampSpSkill() в g_main.cpp (громкий warning + зажим [0, 2] при старте, смене cvar и загрузке сейва), удалена ветка Jedi Master (handicap==50) из Svcmd_Difficulty_f, упрощён g_spskill<3 в wp_saber.cpp. Проверено на живом запуске +set g_spskill 3.
