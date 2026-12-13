---
id: "PIL-03"
title: "Веха D2 — собрать 100% RETAIL-FREE yavin1b (dfscript+NAV+SND) без .pk3"
status: completed
effort: m
tags: ["pil", "пилот"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Финальная интеграция 100% RETAIL-FREE yavin1b без .pk3 на рантайме (подключить .dfscript из ICA-09, навмеш NAV-01, звук SND-11 и e2e-полосу; все 105 .dfo моделей уже готовы в B2-DFO)
- **Источник:** план ворот DF3-Gates-Plan-2026-12-01.md (СЛОВО ВЛАДЕЛЬЦА 01.12)

## Заметки
- 01.12: перенос 19 пропов и 35 NPC yavin1b в .dfo 2.0, 26 скриптов в .dfscript, навмеша в Recast/Detour, звука в OpenAL+EFX; прохождение и полоса регрессии без .pk3.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): PIL-02, MDL-05 и ARC-54 закрыты, 105 .dfo на yavin1b уже работают — переоценено с L до M.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): AI-02 влита в критерий приёмки NAV-01, убрана из списка блокеров.
- 13.12: 100% RETAIL-FREE yavin1b (0 .pk3, пустой fs_cdpath) из data/+assets/ (.dfw+.dfl+.dfnav+.dfo+.dfscript+.dfm+PNG+template/npcs/*.dfscript+text/en/*.def+singular effect/*.efx+singular model/players/*/animevents.cfg+sound/music OpenAL+EFX+levelshots/yavin1b.png), починен предсуществующий ассерт src/core/dfo_g2_types.h:265 (wp_saber.cpp:852, wp_saberLoad.cpp:2399; smokesan 162s PASS), добавлена CI-полоса smokeretailfree (tools/verify/smoke_retailfree.sh: мутация effect/ красная rc=1, san+release PASS; живой yavin1b release/san --null-gpu и lavapipe+validation 3 кадра 0 VUID/ASan/UBSan/LSan PASS), обновлён устаревший с MDL-05 эталон ref_character.png (smokereference 7/7 mae=0.00), commit 1fcb345f

## Итог
- **Коммит кода:** `1fcb345f` (`PIL-03`).
- **Что сделано:**
  - Починен предсуществующий ассерт `src/core/dfo_g2_types.h:265` на `smokesan` (гард `saberent->playerModel >= 0 && saberent->ghoul2.size()` в `wp_saber.cpp:852` и `weaponModel` в `wp_saberLoad.cpp:2399`).
  - Добавлен приоритет singular-путей `data/` (`FMT-10`) в `NPC_stats.cpp` (`model/players/*/animevents.cfg`) и `FxScheduler.cpp` (`effect/*.efx`).
  - Вне git доукомплектована `data/ja/` (бэкап в `temp/df3/backup/pil03-2026-12-13/`): `120` `template/npcs/*.dfscript` и `51` `text/en/*.def` через `df3migrate` (`ui.def` сохранён), `376` `effect/**/*.efx`, `30` `model/players/*/animevents.cfg`, `20` `ext_data/{weapons.dat,items.dat,dms.dat,sabers/*.sab}` (до `FMT-16`/`FMT-17`/`SND-13`), `1` `levelshots/yavin1b.png`, `4 449` англ. звуков `sound/` (без `chr_{d,e,f}`), `11` треков `music/` (`yavin1/swamp_*`, `death_music`, `cinematic_1`, `endcredits`).
  - Добавлена двухрежимная проверка `tools/verify/smoke_retailfree.sh` и CI-полоса `smokeretailfree` (`local.sh`, `ci.yml`, `check_lanes.py`, `lane_map.py`), видна красной на мутации `effect/` (`rc=1`).
  - Обновлён устаревший после `5d1c8364` (`MDL-05`) эталон `tools/verify/goldens/ref_character.png` (+ `retail_baseline.txt`).
- **Проверки:** `san`+`release` (0 новых warning), `san ctest` **81/81 PASS** (`2.59s`), живой 100% RETAIL-FREE `yavin1b` (`0 .pk3`, пустой `fs_cdpath`, `nav_loads=2` с `save`+`load`, `0` `INVALID` FX, `0` OpenAL/ASan/UBSan/LSan/VUID ошибок): `release --null-gpu` PASS, `san --null-gpu` PASS, `release lavapipe+validation` PASS (3 контрольных кадра). Гейты `gate-pil03-final.log` (`27/28` вкл. `smokesan 162s PASS`, `smokenav/jonav`, `smokedfwgeo 1s PASS`, `smokeretailfree 0s PASS`) + `gate-pil03-clean.log` (`13/13` вкл. `policy`, `release`, `tests`, `smoke`, `smokejo`, `smokeretailfree`, `smokereference 7/7 mae=0.00`).
- **Не проверено / риски:** Windows/MSVC сборка и реальный GPU FPS/VRAM/время загрузки на нативном NTFS (в WSL 9p индексация 18 932 рыхлых файлов `data/` занимает ~24 с — уйдёт на NTFS и в `VFS-01` `.dfpack`), живой сквозной плейтест `yavin1b` до `end_level` и оценка звука на слух (следующий шаг `STOP` перед `PIL-04`), прежний тайминговый флейк `smokedfwgeo` под `--null-gpu` + `com_maxfps -1` на простое CPU.
