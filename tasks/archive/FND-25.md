---
id: "FND-25"
title: "Меню сейвов: base[len-4] пишет за стековый буфер 64 байта при длинном имени"
status: completed
effort: m
tags: ["fnd", "интерфейс"]
phase: "1 Фундамент"
completed_at: 2026-12-04
---

## Задача
Меню сейвов: base[len-4] пишет за стековый буфер 64 байта при длинном имени файла; комментарий сейва вставляется в разметку без экранирования
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/ui/rml/cl_rml.cpp:3411-3423
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S16; рабочий ключ S16). Тяжесть: порча памяти. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 30.11 (REG-CLEAN): добавить второй base[len-4] OOB в CL_RmlBuildMissions (cl_rml.cpp:3196) и экранирование CL_RmlEscape во всех 11+ неэкранированных SetInnerRML (A2611-25).
- 04.12: rml_text.h (rml_strip_ext_fits, rml_escape_append/rml_escape); закрыт base[len-4] stack OOB в CL_RmlBuildSaves и CL_RmlBuildMissions + экранирование RML (<,>,&,",') в CL_RmlSetText и всех 11+ SetInnerRML (Saves/Missions/Datapad/EntryRows/Connect/Binds/BindWaiting/Options/UpdateOptions/Moves/Failure/Error/FillColumn/ConsoleTabs); rml_text_test; commit d49b1e6e

## Карточка

# FND-25: Меню сейвов: длинное имя файла не пишет за стековый буфер

- **Пачка:** saves-1 (пилот Claude Code для DF3), порядок: FND-18, FND-19, FND-22, FND-25
- **Слово владельца (дословно, с датой):** 04.10 — аудит фундамента AUD-06, находки чинить по одной (FND-строки эпика «1 Фундамент»); 05.10 — без совместимости с ретейловыми сейвами, отказ — громкий (стоячее решение).
- **Строки реестра:** FND-25 (рабочий ключ S16); AUD-06; OPS-04 (пилот)

## Цель
Имя файла в `saves/`, у которого `len - 4 >= sizeof(base)`, пропускается (или усекается без записи за массив); комментарий и имя карты из файла экранируются для RML (`<`, `>`, `&`, `"`).

## Готово, когда
- [ ] правка в обеих играх, где код раздельный
- [ ] мутация из «Как проверить» была красной до правки и зелёная после
- [ ] сборки san+release без новых warning; гейт по задаче зелёный; коммит `FND-25: <суть>`
- [ ] строка FND-25 закрыта в реестре с sha (навык df3-registry); «Итог» ниже; запись в `docs/DF3/DF3-Foundation-Audit.md` и DF3-State.md

## Где
`src/ui/rml/cl_rml.cpp:~3411-3417`. Отчёт: `audD/saves.md` § S16. Проверка: файл `saves/<70 символов>.sav` под san (ASan) — до правки красное, после — меню открывается, файл пропущен; юнит на экранирование.

## Как проверить
- Новая проверка увидена красной: мутация сейва (как в «Проверка» отчёта) до правки даёт падение/ASan, после — громкий отказ загрузки (ERR_DROP), не падение. Мутации — свой зонд в `temp/df3/cc/<ID>/`.
- Сборки `san` и `release` без новых warning; по задаче — `policy release tests smoke smokejo smokesave smokejosave`; полный набор полос с сейвами (`+smokereplay smokejoreplay smokesaveleak`) — в конце пачки.
- Честные сейвы полос не отвергаются (полосы smokesave/smokejosave зелёные).

## Не трогать / спросить владельца
- Формат сейва не меняется (только чтение и проверки) — `DF3_SAVE_FORMAT_VERSION` не трогать; если правка всё же меняет то, что пишется, — +1 и `check_saveformat.py --update`, сказать в итоге.
- Поведение игры на честных сейвах не меняется.
- Номера строк в отчёте — на HEAD 193489b1, сверить с текущим деревом.

### Уточнения аудита 29.11 (REG-CLEAN)
- Добавить такой же `base[len - 4] = '\0'` stack OOB в `CL_RmlBuildMissions` (`src/ui/rml/cl_rml.cpp:3196-3199`).
- Применить `CL_RmlEscape` (`:3649`) ко всем 11+ неэкранированным `SetInnerRML` (`A2611-25`: `CL_RmlBuildSaves`, `Missions`, `Datapad`, `EntryRows`, `Connect`, `Binds`, `BindWaiting`, `Options`, `UpdateOptions`, `Moves`, `Failure`, `FillColumn`).
- Проверять C++-тестом в `tests/` (`ctest`) — задача про UI-меню, не `ERR_DROP` загрузки сейва.

## Вопросы

## Итог
Закрыто 04.12 (`d49b1e6e`). Вынесены чистые хелперы `src/ui/rml/rml_text.h` (`df3::rml_strip_ext_fits`, `df3::rml_escape_append`, `df3::rml_escape`). Закрыт stack OOB `base[len-4]` в `CL_RmlBuildSaves` и `CL_RmlBuildMissions` (имена с основой >= `MAX_QPATH` пропускаются). Экранирование (`<`, `>`, `&`, `"`, `'`) применено в `CL_RmlSetText` и во всех 11+ `SetInnerRML` (`A2611-25`). Проба с 74-символьным `.sav` до правки падала по UBSan `index 70 out of bounds for type char [64]` (`rc=1`), после — `rml/load.rml` открывается чисто (`rc=0`). Тест `rml_text_test` + гейт `DF3_SMOKE_NULL_GPU=0` 9/9 зелёный.
