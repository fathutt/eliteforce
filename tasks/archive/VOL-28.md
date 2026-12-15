---
id: "VOL-28"
title: "Брать параметры dfw::FogVolume напрямую без fsh->fogParms + команда fog"
status: completed
effort: s
tags: ["vol", "рендер"]
phase: "m06-fx-atmo"
completed_at: 2026-12-15
---

## Задача
Отвязать tr_dfw.cpp:528-547 от legacy R_FindShader(sf.material)->fogParms — читать color и depthForOpaque напрямую из dfw::FogVolume + опциональная консольная команда fog для лукдева; Q2RTX fog.c и фроксели VOL-27 не нужны
- **Источник:** Кадр Q2RTX 08.09
- **Источник кода:** ПРОВЕРЕНО: Q2RTX fog.c + fog.h, 309 строк, GPLv2+
- **Файл:** src/render/vulkan/tr_dfw.cpp; src/asset/dfw.h

## Заметки
- 08.09: fog.c + fog.h из Q2RTX, 309 строк, GPLv2+, ноль трассировки. Осевые коробки: point_a, point_b, color, half_extinction_distance, softface. Ставятся консольной командой fog БЕЗ правки карты - то есть закрывают и половину VOL-26. Оговорка: потребляет их трассировщик, переносится модель данных и авторинг, марш наш (VOL-27).
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. git grep 'half_extinction|softface|point_a' по code games tools — 0 совпадений; объёмы тумана по-прежнему только браши карты.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Сверка 13.09: объёмы тумана только брашами карты; модель данных Q2RTX fog.c (GPLv2+) переносима. Пересекается с VOL-26 (закрывает его половину) — это сказано в самой строке, дубля нет.
- 30.11 (REG-CLEAN, влито VOL-26): команда fog и зоны тумана Q2RTX fog.c.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач): «перецелить»): сжато до S и перецелено на нативный dfw::FogVolume без Q2RTX fog.c и фрокселей.
- 15.12 (8485a4ec): прямой разбор color и depthForOpaque из dfw::FogVolume через dfw::ResolveFogVolumeParams() без legacy fsh->fogParms + починка заполнения fog_t::color в tr_dfw.cpp + живая консольная команда fog [off | r g b depth [planeZ]]; red-first dfw_test и гейт 13/13 (вкл. fog) PASS.
