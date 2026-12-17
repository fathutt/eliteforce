---
id: "BEN-33"
title: "Проверить mid-frame загрузку/ресайз *scratch0 в Vulkan-validation полосе"
status: completed
effort: s
tags: ["ben", "стенд"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Добавить синтетический шаг mid-frame вызова RE_UploadCinematic (upload + resize *scratch0) в существующую Vulkan-validation полосу без ретейловых ROQ и новых Xvfb-полос
- **Источник:** находка 26.08
- **Файл:** src/render/vulkan/vk_image.cpp; tools/verify/smoke_headless.sh
- **Источник кода:** НУЖНА ФИКСТУРА, А НЕ ИСТОЧНИК: нужна фикстура, меняющая изображение внутри кадра. Библиотека тут ни при чём

## Заметки
- НАЙДЕНО 26.08. Фикстура не проигрывает синематик, не имеет видео и не меняет размер текстуры во время записи кадра - поэтому все полосы были зелёными, пока собранная сборка не доходила до главного меню на ретейл-данных (FIX-16). Нужен шаг, который заменяет изображение при открытом кадре: маленький ROQ в фикстуре или команда разработчика, которая перезаливает *scratch0.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_image.cpp:1255-1259 «the cinematic replaces / // *scratch0 once a frame, which is the one thing in either game that / // replaces an image mid-frame. NOTHING ON THIS BENCH DOES: the fixture has / // no cinematic, no video, and no texture that changes size while a frame is / // recording, so every lane was green while the shipped build could not reach / // the main menu on real data.» В tools/verify нет ни одного ROQ и ни одной команды, перезаливающей *scratch0 (`grep -rn "scratch0\|roq" tools/` пусто); ближайшее — рунг TEXTURES, а он перечитывает текстуры между кадрами через R_ReloadImages (tools/verify/smoke_headless.sh:1029-1032).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Предмет жив (замена картинки посреди кадра, src/render/vulkan/vk_image.cpp), но предложенный «маленький ROQ в фикстуре» идёт против решения H и CIN-06 (декодеры старых форматов уходят из движка), а ретейловые ролики есть на стенде (/opt/retail) и до сноса загрузчиков читаются; по BENCH-PIC-01 проверка — поведение, а не кадр. ПРАВКА: Новая формулировка: «Стенд не исполняет замену изображения посреди кадра: полоса на ретейловых данных проигрывает ролик (заставка/меню) и утверждает поведение — дошли до главного меню, N кадров ролика загружено в *scratch0, без ошибок валидации; после CIN-06 — тот же тест через интерфейс источника кадров». Фикстурный ROQ не заводить. Пути: code/rd-vulkan → src/render/vulkan.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Стенд ни разу не меняет изображение внутри кадра»
- ФАЙЛ 24.09 по ревью 23.09: было «tools/verify/smoke_headless.sh»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач): «перецеливаем»): сжато до S, обновлены пути, без ретейл-ROQ полосы.
- 17.12: Added r_testCinematicUpload mid-frame *scratch0 64x64->64x64->128x128 upload+draw+resize test in RB_SwapBuffers and wired it into Vulkan-validation base smoke/smokejo lanes.
