---
id: "FMT-11"
title: "Тексты: ретейловые .sp/.str мигратором в text/<язык>/<пакет>.def"
status: completed
effort: m
tags: ["fmt", "данные"]
phase: "6 Подача"
completed_at: 2026-12-06
---

## Задача
Тексты: ретейловые .sp/.str мигратором в text/<язык>/<пакет>.def (Formats §6, 21.10), движок читает только .def; ключ ПАКЕТ_REFERENCE «строго как StringEd»
- **Источник:** общие решения владельца (docs/SHARED), сверка 22.10 при переводе на Claude Code (OPS-04)
- **Пачка/находка:** общие 13–21.10

## Заметки
- СЛОВО ВЛАДЕЛЬЦА 20.10: «17. да» (локализация по модели DF3 Localisation.md); 21.10: «Строго как StringEd». Formats §6 «Тексты и локализация» (21.10): «Ретейл: перевод .uni (DF2), .sp/.str (DF3) — в миграторе, движок читает только .def». Записка DF2 21.10.
- 30.11 (REG-CLEAN): учесть хардкод английского во всех 24 RML и отсутствие ключей DF3_OPT_*/DF3_GROUP_*.
- 06.12 СЛОВО ВЛАДЕЛЬЦА: «делаем все по рекомендациям» — читатель text/<lang>/<pack>.def + конвертер .sp/.str -> UTF-8 .def в df3migrate + assets/text/en/engine.def + перевод 23 RML на ключи + smokestrings/smokeuiloc на .def; старый .sp/.str ридер остаётся только нижним fallback при ретейле до D2.
- 06.12 (5f94138f): добавлен чистый UTF-8 парсер text_def.{h,cpp} (ключи UPPER(pack)_REFERENCE, строгие проверки UTF-8 и экранирований) и послойный обход VFS FS_ForEachLayerFile (files.cpp); интегрирована послойная загрузка text/en/*.def -> text/<lang>/*.def в stringed_ingame.cpp поверх нижнего ретейл-fallback .sp/.str (до D2), с точным отчётом источника/перекрытия в команде string <KEY> и одноразовым громким логом промаха + ключом на экране (SE_GetStringOrKey); добавлены платформенные пакеты assets/text/en/{engine,df3_opt,df3_group,df3_bind}.def (staging cmake/text.cmake + manifest.py) и игровые games/{ja,jo}/text/en/ui.def; все 23 .rml переведены на data-l10n с автолокализацией и сменой языка в cl_rml.cpp (0 остатков хардкодного английского); добавлены конвертеры .sp/.str -> UTF-8 .def (с Windows-1252 и #same) в tools/migrate/text_def.{h,cpp}; обновлены smokestrings/smokeuiloc на .def, добавлен text_def_test и round-trip тесты в migrate_test; san+release+ctest 64/64 и 65/65+гейт 21/21 зелёные.
