---
id: "FND-70"
title: "Изображение, заменённое между кадрами, уничтожается после ожидания только своего"
status: completed
effort: l
tags: ["fnd", "vulkan"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
Изображение, заменённое между кадрами, уничтожается после ожидания только своего слота командного буфера - предыдущий кадр в другом слоте может его ещё читать (ролик сменил размер, слив очереди декодирования, пересборка куба неба)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_image.cpp:2331-2384; vk_frame.cpp:1237-1247
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-01; рабочий ключ V01). Тяжесть: use-after-free на GPU. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 30.11 (REG-CLEAN, влито FIX-23): кроме vk_retire_image починить in-place vkUpdateDescriptorSets без UPDATE_AFTER_BIND (vk_image.cpp:2496-2508); зависит от FND-121 (timelineSemaphore в Release) и FND-71; проверять с DF3_SMOKE_NULL_GPU=0.
- 03.12: общая очередь vk.retired_images[] по vk.timeline (vkGetSemaphoreCounterValue >= max(frameValue,uploadValue), штамп vk.frameValue для mid-frame) + влитая FIX-23 (отставка и vkFreeDescriptorSets старого descriptor_set, новый set при замене, vk_bind после vk_create_image в RE_UploadCinematic); тест vk_retire_queue_test; DF3_SMOKE_NULL_GPU=0 8/8 (вкл. smokecutscene/smokejocutscene); commit 358c4b8f

## Карточка

# FND-70: образ, заменённый между кадрами, не уничтожается под чужим кадром

- **Пачка:** vk-1 (1/1), после loud-1 (нужен громкий VK_CHECK)
- **Слово владельца (дословно, с датой):** 04.10 — аудит фундамента AUD-06, находки чинить по одной; 26.10 по аудиту OPS-05: «заводим строки»; порядок пачек — «пиши» (26.10, на предложение: молчаливые отказы → FND-70 → saves-1 → подготовка слияния).
- **Строки реестра:** FND-70 (V01, критично)

## Цель
Отставленный `VkImage` хранит значение timeline последней отправки, которая могла его читать (`max(frameValue, uploadValue)`), и освобождается по `vkGetSemaphoreCounterValue >= value`, а не по номеру своего слота командного буфера.

## Готово, когда
- [x] валидация (sync + object lifetime) молчит на ролике, меняющем размер, и на пересборке неба
- [x] кадры полос не сдвинулись
- [x] сборки `san` и `release` без новых warning; гейт по задаче (AGENTS.md «Проверки»); коммит `FND-70: <суть>`
- [x] строка FND-70 закрыта в реестре с sha (df3-registry); «Итог» ниже; DF3-State.md

## Где
`src/render/vulkan/vk_image.cpp:2331-2361, 2376-2384, 3333-3358`, `vk_frame.cpp:1230-1247, 1934-1936`; разбор — `temp/df3/c1004/audD/vulkan.md` V-01.

## Как проверить
Полоса с `VK_LAYER_KHRONOS_validation` (sync + lifetime) и двумя cin-последовательностями разного разрешения подряд; при возможности — искусственная задержка GPU. До правки — VUID-vkDestroyImage-image-01000, после — тишина. Гейт + `smokecutscene smokejocutscene`.

## Не трогать / спросить владельца
- Поведение игры не меняется, кроме того, что описано в «Цели»; любое наблюдаемое изменение сверх неё — вопрос владельцу.
- Один механизм платформы для обеих игр (библия 13.10, слово владельца 22.10); правка в `ja/` и `jo/` — только пока файлы не сведены (ARC-03), одинаково в обоих.
- Номера строк — по аудиту на 8afca4db; сверить с деревом.

### Уточнения аудита 29.11 (REG-CLEAN, влита `FIX-23`)
- **Зависимости:** строго после `FND-71` и **`FND-121`** (`VkPhysicalDeviceTimelineSemaphoreFeatures.timelineSemaphore` сейчас вырезано `#ifdef _DEBUG` в `vk_instance.cpp:545-550`).
- **Влита `FIX-23` (`A2611-10`):** кроме `vk_retire_image` (`vk_image.cpp:2351-2386`) починить in-place `vkUpdateDescriptorSets` на занятом дескриптор-сете (`vk_image.cpp:2496-2508`), иначе validation всё равно упадёт с `VUID-vkUpdateDescriptorSets-None-03047`.
- Проверять с `DF3_SMOKE_NULL_GPU=0` и Vulkan validation layer.

## Вопросы

## Итог
- 03.12 (`358c4b8f`): пер-слотовый `vk_tess_t::retired_image[]` заменён на общую очередь устройства `vk.retired_images[]` (`vk_retire_queue.h`), освобождаемую по `vkGetSemaphoreCounterValue(vk.timeline) >= timeline_value`; между кадрами ожидается `max(frameValue, uploadValue)` с предварительным flush staging, внутри кадра — `VK_RETIRE_PENDING_FRAME` со штамповкой `vk.frameValue` после сабмита в `vk_end_frame`. Закрыта влитая `FIX-23`: `image->descriptor_set` отставляется и освобождается через `vkFreeDescriptorSets` вместе с `VkImage`/`VkImageView`/`VmaAllocation` (плюс принудительный слив до `vkResetDescriptorPool`/`vkDestroyDescriptorPool`), при замене выделяется свежий `VkDescriptorSet`, в `RE_UploadCinematic` перенесён `vk_bind(image)` после `vk_create_image`. Добавлен тест `vk_retire_queue_test` (`ctest`), гейт `DF3_SMOKE_NULL_GPU=0` (`policy release tests smoke smokejo smokevidrestart smokecutscene smokejocutscene`): 8/8 PASS.
