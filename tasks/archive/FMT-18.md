---
id: "FMT-18"
title: "Перевести wp_saberLoad на прямой .dfscript и снести cl_saber.cpp"
status: completed
effort: m
tags: ["fmt", "форматы"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Перевести загрузчик сабель wp_saberLoad.cpp на прямой .dfscript и удалить дублирующий парсер сабель в src/client/cl_saber.cpp
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/game/common/sim/wp_saberLoad.cpp, src/client/cl_saber.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 2/3 разбиения FMT-16.
- 17.12: Создан единый .dfscript каталог сабель src/core/saber_catalog.{h,cpp}; wp_saberLoad.cpp переведён на прямое чтение template/sabers/*.dfscript и sabers.dfscript без SaberParms[1MB], ext_data.h и 150-ключевого хэша; удалён дублирующий парсер src/client/cl_saber.{h,cpp} (UI-превью клинков и команда sabers перенесены в src/ui/rml/cl_rml.cpp поверх df3::saber::Catalog); расширены kSaberKeys, DF3-Game-Description-Keys.md и ConvertSabersToDfscript; сконвертированы 17 .sab файлов data/ja в data/ja/template/sabers/*.dfscript (бэкап в temp/df3/backup/pre-fmt18-2026-12-17), обновлена фикстура smokermlsettings; тесты saber_load_test (RED->GREEN).
