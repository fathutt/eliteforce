---
id: "FND-89"
title: "Хэндлы текстур RmlUi протухают на загрузке карты"
status: completed
effort: m
tags: ["fnd", "интерфейс"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
Хэндлы текстур RmlUi протухают на загрузке карты: документы переживают CL_FlushMemory (re.Shutdown(0,0) без CL_RmlRendererLost), Rml::ReleaseTextures не зовётся
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/ui/rml/cl_rml_render.cpp, src/ui/rml/cl_rml_font.cpp, src/client/cl_main.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\client.md 4; рабочий ключ K04). Тяжесть: висячие хэндлы. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 30.11 (REG-CLEAN, влито FND-90): добавить реализацию Df3RmlFontEngine::ReleaseFontResources() (cl_rml_font.cpp:199) и очистку faces (:222-255); проверять с DF3_SMOKE_NULL_GPU=0.
- 03.12 (loud-1, вкл. влитую FND-90): CL_FlushMemory вызывает CL_RmlRendererLost() до re.Shutdown; CL_RmlRendererLost работает при любом rml_active и вызывает Rml::ReleaseTextures() и Rml::ReleaseFontResources(); реализован Df3RmlFontEngine::ReleaseFontResources() (очистка faces и fallbackFont) и обновление граней на месте в Register() без дублей. Проверено под lavapipe+validation (DF3_SMOKE_NULL_GPU=0): rml/icons.rml до/после смены карты (yavin2->t1_sour) и vid_restart — 0 отличающихся пикселей, гейт 12/12 зелёный, commit e94ffbbb.

## Карточка

# FND-89: хэндлы текстур RmlUi не протухают на смене карты

- **Пачка:** loud-1 «молчаливые отказы» (1/6…6/6): SAV-20, ENG-08, ENG-09, UI-95, FND-71, FND-89
- **Слово владельца (дословно, с датой):** 04.10 — аудит фундамента AUD-06, находки чинить по одной; 26.10 по аудиту OPS-05: «заводим строки»; порядок пачек — «пиши» (26.10, на предложение: молчаливые отказы → FND-70 → saves-1 → подготовка слияния).
- **Строки реестра:** FND-89 (рабочий ключ K04); связано UI-95, FND-90

## Цель
`CL_FlushMemory` перед `re.Shutdown` вызывает `CL_RmlRendererLost()`, а тот — `Rml::ReleaseTextures()`; текстуры документов RmlUi перерегистрируются после смены карты и `vid_restart`.

## Готово, когда
- [ ] после смены карты иконки и картинки меню те же, что до неё
- [ ] сборки `san` и `release` без новых warning; гейт по задаче (AGENTS.md «Проверки»); коммит `FND-89: <суть>`
- [ ] строка FND-89 закрыта в реестре с sha (df3-registry); «Итог» ниже; DF3-State.md

## Где
`src/ui/rml/cl_rml_render.cpp:125-160`, `src/client/cl_main.cpp:147-167`, `cl_rml.cpp:5101-5109`; разбор — `temp/df3/c1004/audD/client.md` § 4.

## Как проверить
`cl_rmlMenu rml/icons.rml` → снимок → `map <любая>` → снова открыть → снимок; то же через `vid_restart`; до правки картинки чужие/пустые, после — совпадают (`check_shots`-сравнение). Полосы `smoke smokejo`.

## Не трогать / спросить владельца
- Поведение игры не меняется, кроме того, что описано в «Цели»; любое наблюдаемое изменение сверх неё — вопрос владельцу.
- Один механизм платформы для обеих игр (библия 13.10, слово владельца 22.10); правка в `ja/` и `jo/` — только пока файлы не сведены (ARC-03), одинаково в обоих.
- Номера строк — по аудиту на 8afca4db; сверить с деревом.

### Уточнения аудита 29.11 (REG-CLEAN, влита `FND-90`)
- Реализовать `Df3RmlFontEngine::ReleaseFontResources()` (`src/ui/rml/cl_rml_font.cpp:199`) и очистку/перерегистрацию `faces` (`:222-255`), иначе после `CL_FlushMemory` и `vid_restart` `Find()` возвращает старые протухшие хэндлы шрифтов.
- Проверять визуальные полосы с `DF3_SMOKE_NULL_GPU=0`.

## Вопросы

## Итог
