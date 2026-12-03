---
id: "FND-75"
title: "Очередь декодирования изображений переживает RE_Shutdown"
status: completed
effort: m
tags: ["fnd", "vulkan"]
phase: "1 Фундамент"
completed_at: 2026-12-03
---

## Задача
Очередь декодирования изображений переживает RE_Shutdown: поздний слив пишет в image_t, уже освобождённые vk_delete_textures (vid_restart, r_keepImages 0)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/tr_image_pipe.cpp:249-334; tr_init.cpp:2424; vk_image.cpp:2786
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-06; рабочий ключ V06). Тяжесть: use-after-free. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 03.12: добавлена R_ImagePipeCancel() для безопасной отмены очереди декодирования при RE_Shutdown(destroyWindow || !r_keepImages) и в начале R_ImagePipeInit(); R_ImagePipeDrain() + flush staging при сохранении картинок между картами и в R_ReloadImages(); assert R_ImagePipePending()==0 в vk_delete_textures(); commit 34840ef8
