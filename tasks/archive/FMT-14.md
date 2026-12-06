---
id: "FMT-14"
title: "Описание игры DF3 по общей грамматике (DF-Shared-Game-Description.md)"
status: completed
effort: xl
tags: ["fmt", "данные"]
phase: "3 Данные"
completed_at: 2026-12-06
---

## Задача
Описание игры DF3 по общей грамматике (DF-Shared-Game-Description.md): ext_data (.sab, .npc, .veh, weapons.dat, items.dat) и *.cfg → блоки «имя { ключ: значение }», @version, @include/@extend/%база; раскладка data/<игра>/{game,item,weapon,force}.def + template/actor.def для NPC; читов в данных нет
- **Источник:** общий документ docs/SHARED/DF-Shared-Game-Description.md (FMT-141 DF2), утверждён владельцем 27.10
- **Пачка/находка:** описание игры 27.10

## Заметки
- 27.10: записка DF2 (temp/df3/from-df2-27-10-dfo12.md): «утверждён общий документ «описание игры для моддеров» (FMT-141)… Свои файлы переводите сами (§8: … DF3 — ext_data уже в скобках → ключ: значение)». Док §8: «DF3: конфиги игры (*.cfg, ext_data/: сабли, Силы, NPC) уже в скобках — переход к ключ: значение и к раскладке item/weapon/force. Шаблоны NPC — к template/actor.def». Решения владельца 27.10 (док §10): читы из данных убраны полностью; имена snake_case, видимые — ключами строк; HUD — ключом в блоке оружия. Связано: ARC-83 (game.def), FMT-09, FMT-10, FMT-13, FMT-11 (тексты); делать после сведения ARC-03 (одна библиотека читает одно описание).
- 30.11 (REG-CLEAN, влито AST-02): описания перешли на .dfscript (28.10/07.11); включить строгость полей weapons/items (без тихих дефолтов).
- 06.12 СЛОВО ВЛАДЕЛЬЦА: «делаем все по рекомендациям» — порт dfscript.{h,cpp} из DF2; data/{ja,jo}/game.dfscript (3 сложности easy/normal/hard, без 4-й) + weapons/items/force/sabers/vehicles/template/actor со строгостью AST-02 и конвертером в df3migrate; ретейл-парсеры остаются нижним fallback до D2; .efx не включать; отдельный DF3-Game-Description-Keys.md + check_game_keys.py.
- 06.12 (4241cd96): портирован парсер dfscript.{h,cpp} из DF2; добавлен строгий AST-02 загрузчик game_desc.{h,cpp} (177 ключей, 3 сложности easy/normal/hard, без тихих дефолтов); написаны games/{ja,jo}/game.dfscript и games/ja/campaign.dfscript (удалён df3_tiers.txt); добавлены конвертеры ext_data (.dat/.sab/.veh/.vwp/.npc, без .efx) в tools/migrate/game_def.{h,cpp}; справочник docs/DF3/DF3-Game-Description-Keys.md + гейт tools/ci/check_game_keys.py (0 расхождений); юнит- и round-trip тесты game_desc_test + migrate_test; san/release + ctest 63/63 и 64/64 + гейт 14/14 зелёные.
