---
id: "PBR-32"
title: "Авто-экспозиция не ведёт себя как ключ среднесерого"
status: completed
effort: m
tags: ["pbr", "рендер"]
phase: "4 Рендер"
completed_at: 2026-12-07
---

## Задача
Авто-экспозиция не ведёт себя как ключ среднесерого
- **Источник:** находка 28.08
- **Файл:** code/rd-vulkan/vk_bloom.cpp, code/rd-vulkan/tr_init.cpp
- **Источник кода:** ПРОВЕРЕНО: Q2RTX tone_mapping_histogram.comp + tone_mapping_curve.comp + tone_mapping.c, GPLv2+

## Заметки
- 08.09: ответ, вероятно, лежит готовым в RTX-ветке JKSunny - tone_mapping_histogram.comp (239) + tone_mapping_curve.comp (344) + vk_rtx_tonemap.cpp (351), тонмаппер Q2RTX целиком: гистограмма и адаптивная кривая, 23 cvar-а tm_*. Ноль трассировки. Единственные ссылки на G-буфер в apply.comp - две строки отладочного вида, выбрасываются.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЧАСТИЧНО. Ключ среднесерого реализован и включён: vk_bloom.cpp:199 target = r_autoExposureKey->value / lum; с зажимами min/max, лейн гоняет ключ 0.18/0.9 (smoke_headless.sh:2292). НЕ сделано главное: среднее ЛИНЕЙНОЕ, не логарифмическое, гистограммы нет — vk_bloom.cpp:243 «A linear average and not a log average ... Written down rather than done». Источник (тонмаппер Q2RTX из ветки JKSunny) остаётся в силе.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: Название неверно: ключ среднесерого уже работает (сверка 13.09: vk_bloom.cpp:199 target = key / lum, полоса гоняет 0.18/0.9); не сделано только логарифмическое среднее/гистограмма (vk_bloom.cpp:243 «A linear average and not a log average… Written down rather than done»). ПРАВКА: частично: «Автоэкспозиция: логарифмическое среднее или гистограмма вместо линейного среднего (src/render/vulkan/vk_bloom.cpp); источник — тонмаппер Q2RTX (GPLv2+)».
- 07.12: 3aeebe6b: 1x1 линейное среднее заменено на readback мипа 64x64 и 64-биновую лог-гистограмму с отсечением 42%/95% хвостов (vk_hdr_analysis.h + vk_hdr_analysis_test); цели C-LOOK достигнуты (kejim_post med_L=0.202 dark 27.8%, yavin1b 0.277, hoth2 0.652), smoketonemap зелена.
