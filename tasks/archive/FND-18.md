---
id: "FND-18"
title: "G2_LoadGhoul2Model: счётчики из сейва без проверки перед resize"
status: completed
effort: s
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
completed_at: 2026-12-04
---

## Задача
G2_LoadGhoul2Model: счётчики из сейва без проверки перед resize (length_error -> terminate); счётчик 0 пропускает проверку «прочитано всё»
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/G2_misc.cpp:1721-1778
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S9; рабочий ключ S9). Тяжесть: падение/нехватка памяти. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 04.12: G2_LoadGhoul2Model проверяет счётчики model/surface/bone/bolt по остатку чанка GHL2 до resize, NUL на mFileName, границы boneNumber/bolt surfaceNumber, ensure_all_data_read() при model_count==0; ISavedGame::get_buffer_offset, g2_save_bounds.h + g2_save_bounds_test; DF3_SAVE_FORMAT_VERSION 27->28; commit 35225d1c

## Карточка

# FND-18: G2_LoadGhoul2Model: счётчики из сейва — с границами

- **Пачка:** saves-1 (пилот Claude Code для DF3), порядок: FND-18, FND-19, FND-22, FND-25
- **Слово владельца (дословно, с датой):** 04.10 — аудит фундамента AUD-06, находки чинить по одной (FND-строки эпика «1 Фундамент»); 05.10 — без совместимости с ретейловыми сейвами, отказ — громкий (стоячее решение).
- **Строки реестра:** FND-18 (рабочий ключ S9); AUD-06; OPS-04 (пилот)

## Цель
Счётчики моделей/поверхностей/костей/болтов в чанке GHL2 проверяются до resize: `0 <= count <= оставшиеся_байты / минимальный_размер_записи`, иначе `throw_error` (громкий отказ). `ensure_all_data_read()` и при `model_count == 0`. Сейчас `count=-1` даёт `std::length_error` -> `std::terminate`, большой count — гигабайты аллокации.

## Готово, когда
- [ ] правка в обеих играх, где код раздельный
- [ ] мутация из «Как проверить» была красной до правки и зелёная после
- [ ] сборки san+release без новых warning; гейт по задаче зелёный; коммит `FND-18: <суть>`
- [ ] строка FND-18 закрыта в реестре с sha (навык df3-registry); «Итог» ниже; запись в `docs/DF3/DF3-Foundation-Audit.md` и DF3-State.md

## Где
`src/render/vulkan/G2_misc.cpp` (G2_LoadGhoul2Model, ~1721-1778), `src/render/ghoul2/ghoul2_shared.h:679-691`. Отчёт: `temp/df3/c1004/audD/saves.md` § S9 (там же подозрение про boneNumber/surfaceNumber — проверить, если дёшево; иначе вопросом в «Итог»).

## Как проверить
- Новая проверка увидена красной: мутация сейва (как в «Проверка» отчёта) до правки даёт падение/ASan, после — громкий отказ загрузки (ERR_DROP), не падение. Мутации — свой зонд в `temp/df3/cc/<ID>/`.
- Сборки `san` и `release` без новых warning; по задаче — `policy release tests smoke smokejo smokesave smokejosave`; полный набор полос с сейвами (`+smokereplay smokejoreplay smokesaveleak`) — в конце пачки.
- Честные сейвы полос не отвергаются (полосы smokesave/smokejosave зелёные).

## Не трогать / спросить владельца
- Формат сейва не меняется (только чтение и проверки) — `DF3_SAVE_FORMAT_VERSION` не трогать; если правка всё же меняет то, что пишется, — +1 и `check_saveformat.py --update`, сказать в итоге.
- Поведение игры на честных сейвах не меняется.
- Номера строк в отчёте — на HEAD 193489b1, сверить с текущим деревом.

### Уточнения аудита 29.11 (REG-CLEAN)
- Устаревший воркфлоу «пилот Claude Code / OPS-04» снят (единое окно Antigravity WSL `ivan`). Тест на мутированный сейв писать в `tests/` (`ctest`, `BEN-111`), полосы `smokesave smokejosave` идут под `--null-gpu`.

## Вопросы

## Итог
Закрыто 04.12 (`35225d1c`). В `G2_LoadGhoul2Model` добавлена проверка счётчиков `model_count`/`surface_count`/`bone_count`/`bolt_count` по оставшимся байтам чанка `GHL2` до `resize`, NUL-проверка `mFileName`, проверка границ `boneNumber`/`bolt.surfaceNumber` (подозрение из отчёта S9 закрыто в том же коммите), и `ensure_all_data_read()` при `model_count == 0`. `DF3_SAVE_FORMAT_VERSION` поднята `27 -> 28` (`check_saveformat.py` хэширует `G2_LoadGhoul2Model`). Мутации `model_count=-1` (было `Assertion num>=0`, `rc=2`) и `model_count=0` с хвостом 4 байта (было молча загружено) дают громкий `ERR_DROP` (`rc=0`); честный сейв грузится чисто. Тест `g2_save_bounds_test` + гейт 7/7 зелёный.
