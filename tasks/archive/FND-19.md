---
id: "FND-19"
title: "Строки из сейва используются как C-строки без проверки NUL"
status: completed
effort: s
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
completed_at: 2026-12-04
---

## Задача
Строки из сейва используются как C-строки без проверки NUL (CVAR, CSDA, CVSV, COMM, MPCM, FXFN, RSTR); пустой чанк даёт nullptr
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/server/sv_savegame.cpp:449-985,1204; FxScheduler.cpp:148; g_roff.cpp:961
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S10; рабочий ключ S10). Тяжесть: чтение за границей. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 04.12: единый валидатор строковых чанков saved_game_cstring.h (DF3_SgValidateCString/CopyCString, sg_checked_cstring/sg_ensure_cstring/sg_try_copy_cstring) применён к CVAR/VALU/CSDA/CVSV/AMMO/IVTY/FPLV/COMM/MPCM/SG_GetSaveGameComment/FXFN/RSTR + отказ CS_SYSTEMINFO и проверка счётчиков; save_cstring_test; commit 7e7e9124

## Карточка

# FND-19: Строки из сейва — только с NUL в пределах чанка

- **Пачка:** saves-1 (пилот Claude Code для DF3), порядок: FND-18, FND-19, FND-22, FND-25
- **Слово владельца (дословно, с датой):** 04.10 — аудит фундамента AUD-06, находки чинить по одной (FND-строки эпика «1 Фундамент»); 05.10 — без совместимости с ретейловыми сейвами, отказ — громкий (стоячее решение).
- **Строки реестра:** FND-19 (рабочий ключ S10); AUD-06; OPS-04 (пилот)

## Цель
Один помощник чтения строкового чанка (размер >= 1, <= ёмкости, последний байт NUL; иначе отказ загрузки), и на него переведены все места из отчёта: SG_ReadCvars (CVAR/VALU), SG_ReadServerConfigStrings (CSDA), ReadGame (`s[MAX_STRING_CHARS]`), SG_ReadSavegame (`sComment`, `sMapCmd`), SG_GetSaveGameComment -> меню, FxScheduler FXFN, g_roff RSTR. Пустой чанк больше не даёт `std::string(nullptr)`.

## Готово, когда
- [ ] правка в обеих играх, где код раздельный
- [ ] мутация из «Как проверить» была красной до правки и зелёная после
- [ ] сборки san+release без новых warning; гейт по задаче зелёный; коммит `FND-19: <суть>`
- [ ] строка FND-19 закрыта в реестре с sha (навык df3-registry); «Итог» ниже; запись в `docs/DF3/DF3-Foundation-Audit.md` и DF3-State.md

## Где
`src/server/sv_savegame.cpp` (~449-510, 565-595, 643-692, 918-985, 1204-1216), `src/ui/rml/cl_rml.cpp:~3420`, `src/game/common/cgame/FxScheduler.cpp:~148`, `src/game/common/game/g_roff.cpp:~961`. Отчёт: `audD/saves.md` § S10. Юнит-тест помощника — в `tests/` (образец заголовочного теста — `snd_dsp_test`).

## Как проверить
- Новая проверка увидена красной: мутация сейва (как в «Проверка» отчёта) до правки даёт падение/ASan, после — громкий отказ загрузки (ERR_DROP), не падение. Мутации — свой зонд в `temp/df3/cc/<ID>/`.
- Сборки `san` и `release` без новых warning; по задаче — `policy release tests smoke smokejo smokesave smokejosave`; полный набор полос с сейвами (`+smokereplay smokejoreplay smokesaveleak`) — в конце пачки.
- Честные сейвы полос не отвергаются (полосы smokesave/smokejosave зелёные).

## Не трогать / спросить владельца
- Формат сейва не меняется (только чтение и проверки) — `DF3_SAVE_FORMAT_VERSION` не трогать; если правка всё же меняет то, что пишется, — +1 и `check_saveformat.py --update`, сказать в итоге.
- Поведение игры на честных сейвах не меняется.
- Номера строк в отчёте — на HEAD 193489b1, сверить с текущим деревом.

### Уточнения аудита 29.11 (REG-CLEAN)
- Устаревший воркфлоу «пилот Claude Code / OPS-04» снят. Проверять C++-тестом в `tests/` (`ctest`, `BEN-111`) + `--null-gpu` полосы `smokesave smokejosave`.

## Вопросы

## Итог
Закрыто 04.12 (`7e7e9124`). Создан единый валидатор `src/core/saved_game_cstring.h` (`DF3_SgValidateCString`, `DF3_SgCopyCString`, `df3::sg_checked_cstring`/`sg_ensure_cstring`/`sg_try_copy_cstring`), переведены все места из S10 (`CVAR`/`VALU`, `CSDA` + отказ `CS_SYSTEMINFO`, `CVSV`/`AMMO`/`IVTY`/`FPLV`, `COMM`/`MPCM` в `SG_ReadSavegame` и `SG_GetSaveGameComment`, `FXFN`, `RSTR` + `len >= 1` и проверка `ROFF`). Формат на диске не менялся (`DF3_SAVE_FORMAT_VERSION` осталась 28). Мутации `CVAR` без NUL, пустой `CVAR` (0 байт) и `COMM` без NUL до правки загружались молча, после — громкий `ERR_DROP` (`rc=0`). Тест `save_cstring_test` + гейт 7/7 зелёный.
