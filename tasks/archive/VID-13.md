---
id: "VID-13"
title: "Отвязать vid_restart от 99% настроек"
status: completed
effort: m
tags: ["vid", "движок"]
---

## Задача
Отвязать vid_restart от 99% настроек: классификация 44 латченых настроек рендерера
- **Источник:** заявка 27.08
- **Файл:** code/rd-vulkan/tr_init.cpp

## Заметки
- ЗАЯВКА 27.08: "отвязка vid_restart от 99% настроек". Прочитано, ГДЕ каждая из 44 CVAR_LATCH-настроек рендерера читается (grep по имени переменной, tr_init.cpp и tr_local.h исключены как места регистрации). Групп получилось семь, и настоящего перезапуска устройства требует одна: r_device, r_presentBits, r_hdr, r_uploadQueue (vk_instance.cpp, создание устройства и swapchain-формата). Остальным нужно меньше: пересоздание вложений (r_ext_supersample, r_renderScale/Width/Height, r_shadowMapSize, r_bloom), пересоздание конвейеров (r_bloom_threshold, r_bloom_intensity, r_ext_alpha_to_coverage, r_specularMapping), пересоздание сэмплеров (r_ext_max_anisotropy, r_ext_texture_filter_anisotropic), перезагрузка изображений (r_colorMipLevels, r_defaultImage, r_simpleMipMaps, r_genNormalMaps, r_baseNormalX/Y, r_baseParallax, r_overBrightBits), переразбор материалов (r_detailtextures, r_neatsky, r_baseSpecular, r_DynamicGlowAllStages), перезагрузка карты (r_singleShader, r_mapOverBrightBits, r_vertexLight, r_cubeMapping, r_mapGreyScale), перезагрузка моделей (r_weldModelNormals, r_weldModelNormalsAngle). Пятеро читаются каждый кадр и латч у них лишний вовсе: r_surfaceSprites, r_refraction, r_skyCubemap, r_softParticles, r_normalMapping. r_allowExtensions не читается нигде. Подробности - док Vid-Restart-Decoupling.md.
- СДЕЛАНО 27.08 вместе с VID-02: классификация в доке Vid-Restart-Decoupling.md, и первый уровень уже стоит в дереве.
- ПЕРЕНУМЕРОВАНА 13.09 по DOC-03: была VID-01, стала VID-13. Идентификатор VID-01 носили две разные задачи; номер оставлен за открытой строкой про имя ролика с расширением, потому что на неё уже ссылается репозиторий - коммит 48309dc. Эта закрыта и живёт только в истории, поэтому переименована она.
