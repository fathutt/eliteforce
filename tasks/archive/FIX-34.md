---
id: "FIX-34"
title: "На выходе устройство Vulkan не сносится вовсе"
status: completed
effort: s
tags: ["fix", "движок"]
---

## Задача
На выходе устройство Vulkan не сносится вовсе
- **Источник:** находка 27.08
- **Файл:** code/rd-vulkan/vk_init.cpp, code/rd-vulkan/tr_init.cpp, tools/verify/smoke_headless.sh

## Заметки
- СДЕЛАНО 27.08. vk_shutdown получил параметр quitting: когда клиент закрывается насовсем (RE_Shutdown с restarting=qfalse - это только CL_Shutdown), всё наше по-прежнему уничтожается, перепись по-прежнему печатает отчёт, а vkDestroyDevice, vkDestroySurfaceKHR и vkDestroyInstance пропускаются - их и так забирает операционная система. Это единственное, что снимает падение FIX-33 на выходе; померено на его 5120x1440 IMMEDIATE после 12 секунд - выход чистый, крашлог не дописывается. Зафиксировано двумя требованиями: каждый прогон обязан сказать 'vk_shutdown: leaving the device to the operating system', а полоса smokevidrestart - ещё и 'vk_shutdown: destroying the device', иначе первое требование выполнял бы движок, который никогда не уничтожает устройство.
