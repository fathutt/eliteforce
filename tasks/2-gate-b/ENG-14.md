---
id: "ENG-14"
title: "Горячая перезагрузка ассетов, материалов, UI, света и уровня (efsw, devMode)"
status: pending
effort: m
tags: ["eng"]
phase: "8 Процесс"
---

## Задача
Горячая перезагрузка ассетов, материалов, UI, света и уровня (efsw, devMode)
- **Блокер:** FMT-09, MAT-03, FMT-03
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 06.12 (записка KOTOR HARV-06)
- **Файл:** third_party/efsw/, src/core/file_watcher.{h,cpp}, src/core/files.cpp, src/core/common.cpp, src/render/vulkan/{vk_image,tr_image_load,tr_shader,tr_dfw,vk_shaders}.cpp, src/ui/rml/cl_rml.cpp, tests/file_watcher_test.cpp
- **Источник кода:** SpartanJ/efsw v1.4.1 (MIT) + ours

## Заметки
- 06.12, СЛОВО ВЛАДЕЛЬЦА 06.12: «вариант отличный, заводим задачу и делаем перед C» (пересмотр отказа по визуальным итерациям карт; скрипты по ICA-05 по-прежнему без hot-reload). Архитектура по записке KOTOR HARV-06 (F:/kotor/temp/note-for-df3-hot-reload.md, 3e640d528) с адаптацией под DF3: (1) вендорировать SpartanJ/efsw v1.4.1 (MIT) в third_party/efsw/ (один статический таргет, без install/shared); (2) PIMPL FileWatcher в core: фоновый колбэк только пишет в pending map под mutex, фильтр .tmp/~/.swp/.part, дебаунс ~75 мс, teardown watcher до listener, исключение user/ (saves/logs/config), дренаж строго на главном потоке в Com_Frame вне кадра; (3) строгий рубильник r_hotReload (по умолчанию 0 в релизе, CI и реплеях DET-10); (4) контуры перезагрузки с last-known-good на ошибках: точечный in-place reload одного image_t* поверх R_ReloadImages + vk.retired_images[] + сброс negative image cache и индекса рыхлых файлов VFS (чтобы новые файлы подхватывались без рестарта); точечная перепарсовка одного .dfm -> shader_t + пересборка пайплайна; in-place перезалив light/<map>.dfl (lightmaps/deluxemaps/lightGrid без сброса камеры); при правке level/<map>.dfw — сохранение origin/angles игрока + чистый reload карты + возврат setviewpos; RmlUi (.rcss ReloadStyleSheet, .rml переоткрытие, UI-текстуры Rml::ReleaseTextures); переоткрытие assets/shaders.pak + сброс pipeline cache после vkDeviceWaitIdle; (5) C++ тесты file_watcher_test (дебаунс, фильтр .tmp/.swp, вложенные папки, удаление) и тесты in-place reload текстур/.dfm/RmlUi.
