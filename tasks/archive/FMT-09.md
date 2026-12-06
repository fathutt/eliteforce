---
id: "FMT-09"
title: "Свои файлы по Formats §6: определения"
status: completed
effort: m
tags: ["fmt", "данные"]
phase: "3 Данные"
completed_at: 2026-12-06
---

## Задача
Свои файлы по Formats §6: определения — .def, исходники — .src, .txt только служебное стенда, .json — не формат данных; опись своих текстовых файлов DF3 и перевод
- **Источник:** общие решения владельца (docs/SHARED), сверка 22.10 при переводе на Claude Code (OPS-04)
- **Пачка/находка:** общие 13–21.10

## Заметки
- СЛОВО ВЛАДЕЛЬЦА 13.10 (Formats §6): «мне не нравится хранить текстовые конфиги в расширении .txt — это как-то некрасиво»; «это правило по расширениям надо добавить в общие правила». Formats §6 «Состояние на 13.10»: «DF1, DF3 — свои файлы приводят их агенты».
- 30.11 (REG-CLEAN, влито FMT-13): 5 файлов assets/ext_data/* и 4 .shader в assets/materials/* перевести в .dfm/.dfscript.
- 06.12, commit a4033491 (СЛОВО ВЛАДЕЛЬЦА 06.12: «не вполне понимаю, зачем внутри директорий отдельная папка df3... даю добро, стартуем»): assets/df3_manifest.txt переименован в assets/manifest.def (0 .txt в рантайме, 0 .json в поставке/рантайме); все 4 .shader (df3_effects, df3_icons, df3_skies, df3_backdrop) переведены в 5 .dfm (assets/gfx/shield.dfm, assets/icons/{shape,colour}.dfm, games/jo/texture/skies/kejim.dfm, games/shared/texture/kejim/stars_scroll.dfm); текстуры перенесены из лишних подпапок df3/ в singular texture/ (assets/texture/, games/jo/texture/skies/); 4 файла games/shared/ext_data/ atst_drivable.{npc,veh,vwp} переведены в .dfscript под games/shared/template/ с живыми загрузчиками в NPC_stats.cpp и bg_vehicleLoad.cpp (src/game/common/sim/dfscript_parms.{h,cpp}). Проверено полным 25-стадийным гейтом local.sh (policy, release, tests 68/68, smokeicons, smokeshield, smokeshipsky, smokebackdrop, smokewater, smokelevelreset, smokejolevelreset и др. 25/25 PASS).
