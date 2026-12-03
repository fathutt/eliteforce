---
id: "FIX-13"
title: "Вернуть JKX_VK_TRACE в OFF (CMakeLists.txt, engine.yml)"
status: completed
effort: s
tags: ["fix", "долг"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
Вернуть JKX_VK_TRACE в OFF (CMakeLists.txt, engine.yml)
- **Источник:** долг
- **Файл:** CMakeLists.txt, engine.yml:180
- **Пачка/находка:** пачка №1 · долг
- **Эпик: разбор:** сборка с трассой Vulkan по умолчанию - снять вместе с крашем vid_restart (ENG-04, FIX-33)

## Заметки
- Висит с разбора вылета  Сверено 24.08: ЕДИНСТВЕННАЯ строка пачки, которая ещё открыта. engine.yml:180 по-прежнему -DJKX_VK_TRACE=ON, и рядом написано почему: ждёт лога с вылетом, после которого обе строки откатываются вместе.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: .github/workflows/engine.yml:180 — "-DJKX_VK_TRACE=ON", а выше на :173-179 — "PINNED ON, TEMPORARILY. ... Goes back to the expression, and the option in code/rd-vulkan/CMakeLists.txt goes back to OFF, the day that log exists."; code/rd-vulkan/CMakeLists.txt:278 — "option(JKX_VK_TRACE \"Compile the Vulkan renderer's operation trace into a release build\" ON)". Обе строки всё ещё ON.
- СМОТРЕЛ 13.09 И НАМЕРЕННО НЕ ТРОГАЛ. И опция в CMake, и engine.yml прямо пишут, почему трассировка пришпилена: она ждёт лога от единственного человека, который умеет воспроизвести вылет vid_restart, а ENG-04 в реестре ещё открыта. Откатить сейчас значит забрать диагностику, которой всё ещё ждут. Строка закрывается в тот день, когда лог появится, и обе строки откатываются вместе.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Трассировка пришпилена ради лога краша vid_restart, HW-01/ENG-04 открыты — закрывать рано. Проверить имя опции после переименований (JKX_VK_TRACE) и путь: опция теперь в src/render/vulkan/CMakeLists.txt.
- АУДИТ 04.10: закрывать только вместе с FND-71 - выключение отладочного лога убирает единственный след 92 проверяемых вызовов VK_CHECK.
- 30.11 (REG-CLEAN): опция называется DF3_VK_TRACE (src/render/vulkan/CMakeLists.txt:290, engine.yml:183); в Release сейчас включает validation layer и 85 синхронных fopen('./vk_log.log').
- 03.12 (loud-1): DF3_VK_TRACE возвращён в OFF по умолчанию в src/render/vulkan/CMakeLists.txt и в выражение inputs.trace в .github/workflows/engine.yml; отключение трассы сразу вскрыло VUID-VkSemaphoreTypeCreateInfo-timelineSemaphore-03252 в Release (пункт 1 FND-121) — VkPhysicalDeviceTimelineSemaphoreFeatures вынесен из #ifdef _DEBUG в vk_instance.cpp; проверено на Release (vk_log.log не создаётся, 0 ошибок валидации, smokevidrestart зелёный), commit de27cf55.
