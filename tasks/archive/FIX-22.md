---
id: "FIX-22"
title: "vkCmdDrawIndexed: пайплайн использует set 1, а set не привязан"
status: completed
effort: m
tags: ["fix", "рендер"]
phase: "1 Фундамент"
completed_at: 2026-12-07
---

## Задача
vkCmdDrawIndexed: пайплайн использует set 1, а set не привязан
- **Источник:** находка 26.08
- **Файл:** src/render/vulkan/tr_backend.cpp
- **Источник кода:** ПОГЛОЩАЕТСЯ ДРУГОЙ ЗАДАЧЕЙ: вероятно растворяется в BND-01: с bindless наборы дескрипторов на отрисовку исчезают вместе с ошибкой. Проверить ДО того, как чинить отдельно
- **Эпик: разбор:** ошибка слоя валидации Vulkan - UB

## Заметки
- НАЙДЕНО 26.08 в его логе JK2 (kejim_post, валидация в trace-сборке): VUID-vkCmdDrawIndexed-None-08600, 10 раз подряд - лимит дублей. Тот же класс, что уже чинили для set 0 и set 5 в RB_BindDescriptorSets: DrawItem пишет диапазон помеченных сетов, а не текущих. Найти, какой item не просит set 1.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_backend.cpp:664-670 «// A DrawItem records the range of sets that were MARKED since the previous / // item, not the ones that are current, and vk_update_descriptor only marks / // a set when it CHANGES.»; там же:687-698 сторож стоит только на пустом диапазоне «start = drawItem.descriptor_set.start; / if (start == ~0U) { ... return; }». Механизм диапазона не менялся; правки того же класса (a9e2eed, 6af5690 — слой сабмита спрайтов и set 0) датированы 18.08, до находки 26.08. Какой именно item не просит set 1 — только прогоном с валидацией на ретейловом kejim_post.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Только путь и ссылка: дефект валидации жив по сверке 27.08 (диапазон сетов в DrawItem не менялся), ФАЙЛ со старым путём, ИСТ.КОДА ссылается на BND-01, который надо перенумеровать. Прогон на ретейловом kejim_post — линейка, это допустимо. ПРАВКА: открыто: ФАЙЛ → src/render/vulkan/tr_backend.cpp; ИСТ.КОДА — «вероятно растворяется в bindless (новый ID BND-01)»; до правки повторить прогон с валидацией на текущем дереве.
- ФАЙЛ 24.09 по ревью 23.09: было «code/rd-vulkan/tr_backend.cpp»
- 07.12: 3aeebe6b: единый vk_clear_descriptor_cache(), трекинг bound_layout/bound_descriptor_sets[] и DF3_PlanDescriptorBind() в vk_draw_state.h + vk_draw_state_test; set 1 гарантированно привязан при смене layout и после post-process/depth-resolve (0 VUID на ретейловом kejim_post в san+validation).
