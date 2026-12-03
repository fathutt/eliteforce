---
id: "ENG-08"
title: "`catch(const std::exception&)` в `Com_Frame`/`Com_Init` → ERR_DROP/ERR_FATAL с"
status: completed
effort: s
tags: ["eng", "ядро"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
`catch(const std::exception&)` в `Com_Frame`/`Com_Init` → ERR_DROP/ERR_FATAL с текстом; `std::set_terminate` с логом
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #2

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #2: серьёзность важно; зона ядро; доказательство: `common.cpp:427,1609,2245`; связано: FND-64.
- 03.12 (loud-1): catch(const std::exception&) и catch(...) в Com_Init (-> Sys_Error) и Com_Frame (-> ERR_DROP с эскалацией при серии), неаллоцирующий std::set_terminate в src/core/terminate_handler.h (fprintf stderr + abort), отладочная команда test_throw (#if !defined(NDEBUG)) и юнит tests/terminate_handler_test.cpp; WorkerMain в src/core/jobs.cpp остаётся в FND-64, commit 980992d5.

## Карточка

# ENG-08: std::exception не роняет процесс молча

- **Пачка:** loud-1 «молчаливые отказы» (1/6…6/6): SAV-20, ENG-08, ENG-09, UI-95, FND-71, FND-89
- **Слово владельца (дословно, с датой):** 26.10 по аудиту OPS-05: «заводим строки»; порядок пачек — «пиши» (26.10, на предложение: молчаливые отказы → FND-70 → saves-1 → подготовка слияния).
- **Строки реестра:** ENG-08 (аудит #2); связано FND-64

## Цель
`catch(const std::exception&)` в `Com_Frame` и `Com_Init` переводит исключение в ERR_DROP/ERR_FATAL с текстом `what()`; `std::set_terminate` пишет в журнал, что случилось, до аварийного выхода. Сейчас `Com_Error` бросает `int`, ловят два места, остальное — `terminate` без следа.

## Готово, когда
- [ ] `std::bad_alloc`/`std::length_error` из кода кадра — ERR_DROP с текстом, не падение
- [ ] terminate оставляет строку в журнале
- [ ] сборки `san` и `release` без новых warning; гейт по задаче (AGENTS.md «Проверки»); коммит `ENG-08: <суть>`
- [ ] строка ENG-08 закрыта в реестре с sha (df3-registry); «Итог» ниже; DF3-State.md

## Где
`src/core/common.cpp:427,1609,2262`; связано FND-64 (Com_Error из задачи jobs) — не чинить здесь, отметить в «Итог», если задело.

## Как проверить
Тест/зонд: искусственный `throw std::length_error` за cvar-ом отладки (только в san) — до правки terminate, после — ERR_DROP с текстом. Базовый гейт.

## Не трогать / спросить владельца
- Поведение игры не меняется, кроме того, что описано в «Цели»; любое наблюдаемое изменение сверх неё — вопрос владельцу.
- Один механизм платформы для обеих игр (библия 13.10, слово владельца 22.10); правка в `ja/` и `jo/` — только пока файлы не сведены (ARC-03), одинаково в обоих.
- Номера строк — по аудиту на 8afca4db; сверить с деревом.

### Уточнения аудита 29.11 (REG-CLEAN)
- Строка `Com_Frame`: `src/core/common.cpp:2262` (сдвинулась с 2245).
- `src/core/jobs.cpp:91-116` (`WorkerMain`) тоже без `catch` — отметить связь с `FND-64`; в `std::set_terminate` не аллоцировать (safe `fprintf(stderr, ...)` при `std::bad_alloc`).

## Вопросы

## Итог
