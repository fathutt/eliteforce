---
id: "SAV-20"
title: "Сейв: `SavedGame::rename` возвращает результат, `SG_WriteSavegame` отдаёт"
status: completed
effort: s
tags: ["sav", "сейв"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
Сейв: `SavedGame::rename` возвращает результат, `SG_WriteSavegame` отдаёт `qfalse`; на POSIX переименование без предварительного `remove`
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #1

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #1: серьёзность важно; зона сейв; доказательство: `saved_game.cpp:793-813`, `sv_savegame.cpp:1135-1140`, `files.cpp:1120-1121` [П]; связано: FND saves-1.
- 03.12 (loud-1): SavedGame::rename возвращает bool, SG_WriteSavegame чистит current.sav и отдаёт qfalse (исправлен фоллбэк GetString_FailedToOpenSaveGame для JA); атомарное переименование без предварительного remove в FS_MoveUserGenFile и FS_SV_Rename через src/core/fs_atomic_rename.h (rename/MoveFileExA MOVEFILE_REPLACE_EXISTING); добавлен юнит tests/save_rename_test.cpp, красный->зелёный зонд на yavin2 с каталогом blocked.sav, commit ee09d3d7.

## Карточка

# SAV-20: сейв не говорит «Done», если файл не записан

- **Пачка:** loud-1 «молчаливые отказы» (1/6…6/6): SAV-20, ENG-08, ENG-09, UI-95, FND-71, FND-89
- **Слово владельца (дословно, с датой):** 26.10 по аудиту OPS-05: «заводим строки»; порядок пачек — «пиши» (26.10, на предложение: молчаливые отказы → FND-70 → saves-1 → подготовка слияния).
- **Строки реестра:** SAV-20 (аудит #1); связано saves-1

## Цель
`SavedGame::rename` возвращает результат, `SG_WriteSavegame` при неудаче отдаёт `qfalse` и печатает отказ; на POSIX переименование поверх цели без предварительного `remove` (сейчас старый файл удаляется до того, как известно, что новый встал).

## Готово, когда
- [ ] отказ переименования виден игроку и в журнале; старый сейв цел, если новый не встал
- [ ] мутация (rename падает: каталог только для чтения или имя-каталог) была красной до правки
- [ ] сборки `san` и `release` без новых warning; гейт по задаче (AGENTS.md «Проверки»); коммит `SAV-20: <суть>`
- [ ] строка SAV-20 закрыта в реестре с sha (df3-registry); «Итог» ниже; DF3-State.md

## Где
`src/core/saved_game.cpp:793-813`, `src/server/sv_savegame.cpp:1135-1140`, `src/core/files.cpp:1120-1121`; отчёт `temp/df3/audit/22-server-save.md`.

## Как проверить
Зонд в `temp/df3/cc/SAV-20/`: сохранить в каталог без права записи / занять имя каталогом — до правки «Done» и пропавший старый сейв, после — громкий отказ и целый старый. Полосы `smokesave smokejosave`.

## Не трогать / спросить владельца
- Поведение игры не меняется, кроме того, что описано в «Цели»; любое наблюдаемое изменение сверх неё — вопрос владельцу.
- Один механизм платформы для обеих игр (библия 13.10, слово владельца 22.10); правка в `ja/` и `jo/` — только пока файлы не сведены (ARC-03), одинаково в обоих.
- Номера строк — по аудиту на 8afca4db; сверить с деревом.
- Формат сейва не меняется — `DF3_SAVE_FORMAT_VERSION` не трогать.

### Уточнения аудита 29.11 (REG-CLEAN)
- Реальный файл: `src/core/saved_game.cpp:793-813` (и `src/core/saved_game.h`).
- **Windows:** в `src/core/files.cpp:1120-1121` (`FS_MoveUserGenFile`) и `:1390-1394` (`FS_SV_Rename`) использовать `#if defined(_WIN32) MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING)` (по образцу `FS_Rename` на `:1448`), без предварительного `remove`.
- По новой пирамиде (`BEN-111`/`BEN-112`) проверку делать C++-тестом в `tests/` (`ctest`) + `--null-gpu` полосы `smokesave smokejosave`.

## Вопросы

## Итог
