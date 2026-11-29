---
id: "FND-08"
title: "Изгой: class_t = -1 в NPC_stats.cpp:1856 (valley) - тот же корень, что G-03"
status: completed
effort: s
tags: ["fnd", "ии"]
phase: "1 Фундамент"
completed_at: 2026-10-05
---

## Задача
Изгой: class_t = -1 в NPC_stats.cpp:1856 (valley) - тот же корень, что G-03 (неизвестное имя -> -1)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/jo/game/NPC_stats.cpp:1856
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R8). Тяжесть: UB (недопустимое значение enum). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- ПОДТВЕРЖДЕНО ПОВТОРОМ A2 05.10 (59 одиночных карт, сборка san на c6e07ce9): valley.
- 05.10: UBSan на valley - NPC_stats.cpp:1856, class_t = -1 из GetIDForString (неизвестное имя класса, после ARC-87). Ретейловые .npc Изгоя все в таблице (c1004\npcclass.py); у Академии три неизвестных имени - CLASS_GALAK_MECH, CLASS_MORGAN, CLASS_MONMOTHMA. Правка: неизвестное имя -> CLASS_NONE с предупреждением, обе игры.
- СДЕЛАНО 05.10, коммит 6b0f561c (в main): неизвестное имя класса в .npc -> CLASS_NONE с предупреждением (обе игры). Источник на valley - NPC morgankatarn, class "morgan". valley на san - 84 с, rc=0. Гейт: policy release tests smoke smokejo smokesave smokejosave - зелёный.
- 05.10: вопрос владельца про алиасы. Ни одна карта и ни один скрипт ретейла Академии (.bsp/.ibi) эти три NPC не спавнят: Galak_Mech и MorganKatarn - наследство Изгоя, в кампании Академии их нет; MonMothma спавнится только по имени (SP_NPC_MonMothma), класса CLASS_MONMOTHMA в enum нет вовсе. Алиасы меняют поведение только при спавне с консоли/в модах: Galak_Mech получит ~40 веток CLASS_GALAKMECH (броня от сабли/хвата/толчка, взрыв, ИИ меха), MorganKatarn - 3 ветки (нейтральное поведение). Ответ владельцу дан, решение за ним.
