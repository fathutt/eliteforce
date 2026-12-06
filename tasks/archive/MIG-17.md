---
id: "MIG-17"
title: "Починить df3migrate и генераторы"
status: completed
effort: s
tags: ["mig", "данные"]
phase: "3 Данные"
completed_at: 2026-12-06
---

## Задача
Починить df3migrate и генераторы: нормали .md3 255->256, animation.cfg, icons.py, чистка data/ и water_chop.png
- **Источник:** Аудит 29.11 (DF3-Audit-2026-11 / DF3-Backlog-Audit-2026-11)
- **Файл:** tools/migrate/model.cpp, tools/migrate/main.cpp, tools/migrate/gltf.cpp, tools/migrate/migrate.cpp, tools/iconsgen/icons.py, tools/fontgen/build_fonts.py, tools/watergen/build_water.py, tools/audit/g2_lineage.py, tools/audit/vk_lineage.py
- **Источник кода:** ours

## Заметки
- 30.11 (N11 / A2611-23,28): СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да». Решено: (1) model.cpp:503 делитель 255->256 + тест в migrate_test.cpp + бэкап и перегенерация .md3->.glb в data/; (2) main.cpp:1398 краш std::out_of_range на коротких путях animation.cfg; (3) gltf.cpp edge-cases (byteLength:0, пустые channels, UTF-8); (4) migrate.cpp перевести аудио/видео в NotAnAsset + бэкап и чистка 97 лишних файлов (44 .wav, 29 .roq, 23 .mov, desktop.ini) в data/; (5) icons.py:188 flat[1:] (shield.svg) + утечки /tmp в build_fonts.py/icons.py/pair_dead.py + --assets в build_fonts.py; (6) удалить сиротский assets/textures/df3/water_chop.png (275 КБ) и убрать из build_water.py/retail_baseline.txt; (7) убрать хардкод /home/claude и code/ui в tools/audit/{g2,vk}_lineage.py.
- 06.12: закрыто в пачке FIX-AUDIT-2, commit 7bf5ccdd (нормали .md3 /256 + перегенерация 608 .md3->.glb в data/ с бэкапом glbs.tar; фикс animation.cfg rfind; glTF UTF-8/пустые channels/Floats; аудио/видео/desktop.ini в NotAnAsset + перенос 97 лишних файлов в _to_delete/mig17-2026-12-06/; фикс icons.py flat[1:] + перегенерация colour.png + снятие утечек /tmp в icons.py/build_fonts.py/pair_dead.py + --assets в build_fonts.py; удалён water_chop.png + обновлён retail_baseline.txt; убран /home/claude в g2_lineage.py/vk_lineage.py).
