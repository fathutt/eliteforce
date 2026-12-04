---
id: "FND-22"
title: "forcepowerSelect/inventorySelect из сейва индексируют showPowers и инвентарь без"
status: completed
effort: s
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
completed_at: 2026-12-04
---

## Задача
forcepowerSelect/inventorySelect из сейва индексируют showPowers и инвентарь без проверки
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/ja/cgame/cg_main.cpp:2098-2111; bg_pmove.cpp:14164
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S13; рабочий ключ S13). Тяжесть: чтение за границей. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 04.12: проверка границ FPSL (0..MAX_SHOWPOWERS-1) и IVSL (INV_ELECTROBINOCULARS..INV_MAX-1) в CG_ReadTheEvilCGHackStuff с громким G_Error + гарды в PM_CheckForceUseButton, ForcePower_Valid, CG_InventorySelectable и фикс >= INV_MAX в CG_UseItem (единый common/ для JA+JO); cg_select_bounds.h + cg_select_bounds_test; commit 7bac62bb

## Карточка

# FND-22: forcepowerSelect / inventorySelect из сейва — в границах

- **Пачка:** saves-1 (пилот Claude Code для DF3), порядок: FND-18, FND-19, FND-22, FND-25
- **Слово владельца (дословно, с датой):** 04.10 — аудит фундамента AUD-06, находки чинить по одной (FND-строки эпика «1 Фундамент»); 05.10 — без совместимости с ретейловыми сейвами, отказ — громкий (стоячее решение).
- **Строки реестра:** FND-22 (рабочий ключ S13); AUD-06; OPS-04 (пилот)

## Цель
При чтении FPSL и выбора инвентаря значение вне `0..MAX_SHOWPOWERS-1` / `INV_ELECTROBINOCULARS..INV_MAX-1` — отказ загрузки (или зажим, если отказ ломает честные сейвы — тогда объяснить в «Итог»). Обе игры.

## Готово, когда
- [ ] правка в обеих играх, где код раздельный
- [ ] мутация из «Как проверить» была красной до правки и зелёная после
- [ ] сборки san+release без новых warning; гейт по задаче зелёный; коммит `FND-22: <суть>`
- [ ] строка FND-22 закрыта в реестре с sha (навык df3-registry); «Итог» ниже; запись в `docs/DF3/DF3-Foundation-Audit.md` и DF3-State.md

## Где
`src/game/ja/cgame/cg_main.cpp` (~2025-2029, 2098-2111, 2936-2944), `src/game/ja/game/bg_pmove.cpp:~14164,14198`, `src/game/jo/cgame/cg_main.cpp:~1728-1781`. Отчёт: `audD/saves.md` § S13.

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
Закрыто 04.12 (`7bac62bb`). В `CG_ReadTheEvilCGHackStuff` (`src/game/common/cgame/cg_main.cpp`, обе игры) `FPSL` и `IVSL` проверяются через `cg_select_bounds.h` (`0..MAX_SHOWPOWERS-1` и `INV_ELECTROBINOCULARS..INV_MAX-1`) с громким отказом `G_Error` (честные сейвы не страдают: в них `FPSL=0, IVSL=0`, `INV_ELECTROBINOCULARS==0`). Добавлены гарды в `PM_CheckForceUseButton`, `ForcePower_Valid`, `CG_InventorySelectable` и поправлен off-by-one `>= INV_MAX` в `CG_UseItem`. Мутации `FPSL=1000` и `IVSL=999` до правки загружались молча, после — громкий `ERR_DROP` (`rc=0`). Тест `cg_select_bounds_test` + гейт 7/7 зелёный.
