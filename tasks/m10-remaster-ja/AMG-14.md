---
id: "AMG-14"
title: "Финальный верстак светового меча и мастерская в хабе Академии JA (Blender)"
status: pending
tags: ["amg"]
phase: "m10-remaster-ja"
---

## Задача
Заменить временный консольный проп верстака (models/map_objects/hoth/console_on.md3) в зале Академии (yavin/academy_hall и academy2..6) на кастомный PBR-верстак светового меча и оформить мастерскую/хаб-уголок Академии в арт-сессии (/home/ivan/df3-art), сохранив привязку usescript academy_workbench/open -> ja_workbench_menu (+workbench).
- **Источник:** Решение владельца (20.12): кастомизация меча только в JA на физическом верстаке в хабе Академии
- **Файл:** data/ja/level/src/yavin/, data/ja/level/src/academy2..6/, /home/ivan/df3-art

## Заметки
- 20.12: инженерная часть готова (rml/workbench.rml + uimenu workbench, вырезано из JO/датапада/стартового меню); в зале Академии стоит временный рабочий верстак.
- 20.12 (спарринг): в зале Академии (yavin/academy_hall и academy4) также поставлена временная нелетальная спарринг-площадка (ja_sparring_duel_console -> jeditrainer, ja_sparring_remotes_console -> 2x remote_sp, ja_sparring_stop_console -> stop; target_sparring). В арт-сессии оформить тренировочный круг/стойки и заменить временные консоли на финальные пропы/триггеры.
- 20.12 (архитектура хаба, Вариант 1): вместо механической склейки сырых JO-карт в ja/yavin.dfw (переполнение MAX_GENTITIES/лайтмап и дубляж Большого зала) при сборке финального хаба Академии в Blender (/home/ivan/df3-art) собрать единый цельный Праксеум, взяв из Изгоя только нужные зоны без болот: двор/посадочную площадку yavin_temple, yavin_courtyard и крыло испытаний yavin_trial под спарринг и тренировки.
