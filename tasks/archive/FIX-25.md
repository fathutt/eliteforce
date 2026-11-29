---
id: "FIX-25"
title: "vk_flush_staging_buffer может занять aux_fence, пока он ещё чужой"
status: completed
effort: s
tags: ["fix", "рендер"]
---

## Задача
vk_flush_staging_buffer может занять aux_fence, пока он ещё чужой
- **Источник:** находка 26.08
- **Файл:** code/rd-vulkan/vk_image.cpp:1205

## Заметки
- НАЙДЕНО 26.08 при разборе FIX-16. Ветка final оставляет aux_fence_wait=true, а ветка не-final подаёт с тем же vk.aux_fence без ожидания и сброса. Обычный путь спасает vk_wait_staging_buffer в начале vk_upload_image; R_ReloadImages и путь VBO такой гарантии не дают. Чинить вместе: ожидание + сброс командного буфера.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_image.cpp:1272-1284 «if ( final ) { ... VK_CHECK( vkQueueSubmit( vk.queue, 1, &submit_info, vk.aux_fence ) ); / vk.aux_fence_wait = qtrue; / } else { ... VK_CHECK( vkQueueSubmit( vk.queue, 1, &submit_info, vk.aux_fence ) ); / res = vkWaitForFences( vk.device, 1, &vk.aux_fence, VK_TRUE, 5 * 1000000000ULL );» — ветка не-final подаёт с тем же vk.aux_fence, не дождавшись и не сбросив его; сброс делает только vk_wait_staging_buffer (vk_image.cpp:1182-1192), который эта ветка не зовёт. Правка FIX-16 (d7efc17) тронула семафор vk.image_uploaded (vk_image.cpp:1239-1262), забора не касалась.
- СДЕЛАНО 13.09, коммит 722ba3f: заведена vk_wait_aux_fence - ждёт и сбрасывает vk.aux_fence, и БОЛЬШЕ НИЧЕГО. Отдельная от vk_wait_staging_buffer именно поэтому: та ещё сбрасывает staging_command_buffer и обнуляет offset, что правильно перед записью новой загрузки и неправильно изнутри flush, где в командном буфере лежат копии, которые вот-вот подадут - вызов её оттуда подал бы пустую пачку и потерял загрузку. Вызывается перед ОБЕИМИ ветками подачи; на обычном пути это пустышка (vk_upload_image уже ждал). Вторая половина находки оказалась хуже первой: ветка не-final ждала своей подачи и сбрасывала забор, но не трогала vk.aux_fence_wait - истина, пришедшая от прежней final-подачи, переживала уже оплаченный сброс, и следующий vk_wait_staging_buffer ждал пять секунд забора, который никто не собирался сигналить, и звал ERR_FATAL. Теперь флаг снимается. Доводом служит требование самого API: стенд эти три места не достаёт - ни одна полоса не перезагружает изображения и не грузит VBO посреди кадра.
