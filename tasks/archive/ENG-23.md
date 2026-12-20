---
id: "ENG-23"
title: "BUG-4: исправить сдвиг буфера screenshot_png (buffer + offset) и распаковку"
status: completed
effort: s
tags: ["eng"]
completed_at: 2026-12-21
---

## Задача
BUG-4: исправить сдвиг буфера screenshot_png (buffer + offset) и распаковку 10-bit/FP16 форматов в vk_read_pixels
- **Источник:** art-to-engine-bugs.md (BUG-4)
- **Файл:** src/render/vulkan/tr_init.cpp, src/render/vulkan/vk_device_pick.h, src/render/vulkan/vk_frame.cpp, tests/vk_device_pick_test.cpp

## Заметки
- 20.12: Найдены и исправлены две причины BUG-4: (1) R_TakeScreenshotPNG в tr_init.cpp передавал в RE_SavePNG сырой buffer без + offset (при 4-байтном выравнивании R_Hunk_AllocateTempMemory и PADP(...,16) давал сдвиг 8 байт и перестановку каналов RGB->GBR на всех gym_*.png); (2) vk_read_pixels переведён на чистый хелпер vk_unpack_capture_rgb24 в vk_device_pick.h с поддержкой RGBA8/BGRA8/B4G4R4A4/A2B10G10R10/A2R10G10B10/R16G16B16A16_UNORM/R16G16B16A16_SFLOAT (с NaN/HDR clamp). Добавлен юнит-тест testCaptureUnpackRgb24 в vk_device_pick_test (59/59, red->green); ctest 154/154.
