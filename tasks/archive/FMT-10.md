---
id: "FMT-10"
title: "Раскладка по Formats §6 (16.10)"
status: completed
effort: xl
tags: ["fmt", "данные"]
phase: "3 Данные"
completed_at: 2026-12-06
---

## Задача
Раскладка по Formats §6 (16.10): папки data/ в единственном числе (models→model, textures→texture…), исходники в <вид>/src/, без ретейловых расширений в своих данных (.npc/.sab/.veh/weapons.dat/.efx → .def по описи), установка <exe>/data/<id>/ + <exe>/user/<id>/ + <exe>/assets/
- **Источник:** общие решения владельца (docs/SHARED), сверка 22.10 при переводе на Claude Code (OPS-04)
- **Пачка/находка:** общие 13–21.10

## Заметки
- СЛОВО ВЛАДЕЛЬЦА 16.10 (Formats §6): «я бы для простоты клал исходники чего-то прямо внутрь своей директории: level/src. по числу в имени: остановимся на единственном числе. и мне не нравится, что у нас еще остались специфические расширения…». Записка DF2 19.10: у DF3 models/textures, .jpg в data/, пользовательская папка <exe>/games/jedi academy/. Сверить с docs/DF3/Install-Layout.md (PKG-02 04.10) — расхождение решать с владельцем.
- 26.10: записка DF1 23.10 (temp/df3/from-df1-23-10.md), слово владельца в сессии DF1 23.10: «Я правильно понимаю, что в сборке папка игры называется df1? Должна df. df1 - это имя движка, а не игры. И в сборке не нужна папка для реплеев. Реплеи - это исключительно фича для разработки и тестирования». Для DF3: <id> в data/<id>/ и user/<id>/ — имя игры (у нас две игры на платформе — имена игр, не df3), папка лент/повторов не создаётся в сборке игрока без записи. Сверить при FMT-10.
- 30.11 (REG-CLEAN, влито FS-01 и FMT-12): СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да». Решено: общая раскладка 16.10/07.11 (<exe>/assets/, <exe>/data/<id>/game.dfscript, <exe>/user/<id>/) заменяет старый Install-Layout.md 04.10. Включить снятие BASEGAME "base" (из FS-01) и вынос JO/JA данных из assets/ (rml/academy|outcast, df3_tiers.txt, df3_skies/backdrop.shader).
- 06.12 СЛОВО ВЛАДЕЛЬЦА: «делаем все по рекомендациям» — <id> = ja и jo (com_game academy|outcast алиасом до UI-20), логи до выбора игры в user/logs/, реплей-папка не создаётся без записи; переложить папки data/ в единственное число с бэкапом; ретейл .pk3 только явным нижним dev/bench-слоем до D2.
- 06.12 (583edf26): Implemented <exe>/{assets,data/<id>,user/<id>} layout, game discovery via data/*/game.dfscript, startup write-probe, pre-game user/logs/, removed BASEGAME/base_ja/base_jo, moved JO/JA files out of assets/ to games/{shared,ja,jo}/, updated df3migrate + reorganized external data/ plural dirs to singular (backup temp/df3/backup/fmt10-2026-12-06/), game_names_baseline 124->109. Gate 28/28 PASS + ctest 63/63.
