---
id: "FIX-33"
title: "Добавить обход NVIDIA (выход из borderless) перед vkDestroyDevice"
status: completed
effort: s
tags: ["fix", "движок"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Добавить обход драйверного бага NVIDIA (5120x1440 MAILBOX) на редком пути VK_SHUTDOWN_DEVICE (выход из borderless до vkDestroyDevice) + отчёт; обычный vid_restart уже не сносит VkDevice
- **Источник:** находка 27.08
- **Файл:** src/render/vulkan/vk_init.cpp
- **Источник кода:** ЭТО НЕ НАШ ДЕФЕКТ 08.09: по нашему же разбору Vid-Restart-Crash-27-08: падает НЕ наш код. Окно 5120x1440 падает, 5119x1440 чисто; MAILBOX падает, FIFO чисто; нужно 12 секунд в меню. Это независимый переворот страниц в драйвере NVIDIA и его разрушение. Наша работа — обход (не давать окну точно закрыть экран при разрешённом тиринге) и отчёт вендору, а не починка
- **Эпик: разбор:** vid_restart

## Заметки
- НАЙДЕНО и СУЖЕНО 27.08 на его машине, RTX 3070, драйвер 610.74. Условие померено и оно шириной в один пиксель: окно, ТОЧНО закрывающее экран (5120x1440 на столе 5120x1440), режим показа с тирингом (IMMEDIATE или MAILBOX), и около десяти секунд показа. 5119x1440 - чисто. FIFO - чисто. 2560x1440 и 1280x720 - чисто. 1.6 секунды вместо 12 - чисто. Карта не нужна, хватает меню. Обратной дороги нет: переключение на FIFO перед выходом не спасает. Падает и на выходе, и на vid_restart - то есть это про любой снос устройства. Проверено и НЕ помогает: слой валидации молчит весь прогон; перепись говорит nothing left alive (2792 отслежено); забрать все картинки swapchain через acquire с фенсом (две из трёх отдаёт, ту что на экране - никогда); снести поверхность до устройства; подождать 500 мс; спрятать окно; уничтожать swapchain последним; закрыть окно целиком перед сносом; __COMPAT_LAYER=DISABLEDXMAXIMIZEDWINDOWEDMODE. Вывод: дефект драйвера. Обходной путь для игрока - r_swapInterval 1. Наш ответ - не сносить устройство: на выходе сделано (FIX-34), на vid_restart это VID-02. Подробности - док Vid-Restart-Crash-27-08.md.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЧАСТИЧНО. Обход на ВЫХОДЕ сделан: vk_init.cpp:1779 «THE DRIVER IS NOT TAKEN DOWN WHEN THE PROCESS IS ENDING» — устройство, поверхность и экземпляр отдаются ОС при VK_SHUTDOWN_QUIT. Ветка vid_restart не закрыта, и код говорит это сам: vk_init.cpp:1816 «This is NOT a fix for vid_restart, which comes back and therefore has to».
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Предмет жив: обход на выходе сделан (FIX-34), ветка vid_restart открыта (vk_init.cpp:1816 «NOT a fix for vid_restart»); ссылка «на vid_restart это VID-02» больше не годится (VID-02 сделан ступенями, полный vid_restart по-прежнему сносит устройство); пути code/ старые. ПРАВКА: открыто, блокер драйвер; ФАЙЛ: src/render/vulkan/vk_init.cpp; задача: «Полный vid_restart не сносит VkDevice (переиспользовать устройство), проверка на его железе 5120x1440 MAILBOX; отчёт NVIDIA».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «vkDestroyDevice падает в драйвере NVIDIA после показа переворотом»
- ФАЙЛ 24.09 по ревью 23.09: было «code/rd-vulkan/vk_init.cpp»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «6. оставить S»): VK_SHUTDOWN_RESTART уже не сносит VkDevice; оставлен S-обход только для VK_SHUTDOWN_DEVICE.
- 18.12: добавлен обход NVIDIA (WIN_VK_ExitBorderlessForDeviceReset в sdl_window.cpp + вызов перед vkDestroyDevice при vendorID == 0x10DE в vk_init.cpp: выход из fullscreen/borderless + уменьшение ширины на 1px + SDL_SyncWindow/SDL_PumpEvents, восстановление fullscreen на пересоздании устройства). Проверена полоса smokevidrestart (Vulkan validation clean).
