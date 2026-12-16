---
id: "MIG-13"
title: "Удалить мёртвый код WIN_SetGamma и deviceSupportsGamma (SDR sRGB уже готов)"
status: completed
effort: xs
tags: ["mig", "миграция"]
phase: "m05-render-core"
completed_at: 2026-12-16
---

## Задача
Удалить неиспользуемый legacy-код аппаратной гаммы (WIN_SetGamma, glConfig.deviceSupportsGamma в sdl_window.cpp и vk_image_process.cpp); вывод sRGB (SRGB_NONLINEAR + gamma.frag) уже работает, HDR10 и OpenColorIO не нужны
- **Источник:** потеря DEP-09
- **Файл:** src/platform/sdl/sdl_window.cpp; src/render/vulkan/vk_image_process.cpp
- **Источник кода:** ИСТОЧНИК ИЗ КИНО 08.09: OpenColorIO (BSD-3) + VK_EXT_swapchain_colorspace: цветовое пространство вывода перестаёт быть гаммой и становится объявленным преобразованием

## Заметки
- SDL_SetWindowGammaRamp и SDL_SetWindowBrightness убраны из SDL3, потому что на всех нынешних платформах они либо не делали ничего, либо меняли гамму всего рабочего стола. deviceSupportsGamma теперь всегда ложь, и это честный ответ, а не регрессия: r_gamma применяется в кадре (RE_SetColorMappings), и на этом пути были все машины, отвечавшие "нет" и раньше - на Wayland ramp игнорировался, на X11 применялся ко всему рабочему столу. Правильное место для гаммы - цветовое пространство swapchain. Арифметика таблицы в WIN_SetGamma оставлена нарочно: она описывает, чем ramp обязан быть, и понадобится тому, кто будет это делать.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: shared/sdl/sdl_window.cpp:978-991 «HARDWARE GAMMA IS GONE FROM SDL ... SDL2 had SDL_SetWindowBrightness and SDL_SetWindowGammaRamp; both were removed in SDL3 ... glConfig->deviceSupportsGamma = qfalse;» shared/sdl/sdl_window.cpp:1102-1110 «AND NOWHERE TO PUT IT ... The table is still built because the arithmetic in it ... whoever puts gamma back (through the swapchain's colour space, which is where it belongs) will want it.» Работы по цветовому пространству swapchain нет: code/rd-vulkan/vk_swapchain.cpp:239 всё ещё просто desc.imageColorSpace = surface_format.colorSpace;
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Посылка заголовка («гаммы нет») неверна: сама заметка говорит, что r_gamma применяется в кадре (RE_SetColorMappings, проход gamma) и это «не регрессия»; живая работа — объявленное цветовое пространство вывода. ФАЙЛ со старым путём (shared/sdl). ПРАВКА: «Цветовое пространство вывода: выбирать imageColorSpace через VK_EXT_swapchain_colorspace (sRGB, дальше HDR10) вместо неявного surface_format.colorSpace; r_gamma уже в кадре». ФАЙЛ: src/render/vulkan/vk_swapchain.cpp, src/platform/sdl/sdl_window.cpp.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Аппаратной гаммы больше нет: доделать через цветовое пространство swapchain»
- ФАЙЛ 24.09 по ревью 23.09: было «shared/sdl/sdl_window.cpp»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач): «достаточно sdr»): сжато до XS (sRGB уже реализован в vk_instance.cpp + gamma.frag; отказались от HDR10 и OpenColorIO).
- 16.12: удалён мёртвый код аппаратной гаммы (WIN_SetGamma, glConfig.deviceSupportsGamma, s_gammatable_linear, r_ignorehwgamma); вывод sRGB + gamma.frag уже работает штатно.
