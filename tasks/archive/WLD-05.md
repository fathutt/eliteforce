---
id: "WLD-05"
title: "Грубый LOD дальних кластеров"
status: completed
effort: s
tags: ["wld", "мир"]
phase: "m02-world-maps"
completed_at: 2026-12-16
---

## Задача
Грубый LOD дальних кластеров: генерирует конвертер (meshoptimizer simplify), лежит в файле карты; рантайм только выбирает уровень
- **§:** 48
- **Источник:** решение
- **Источник кода:** ПЕРЕСМОТРЕНО 08.09 без оглядки на легаси: meshopt_simplify из meshoptimizer (MIT) — LOD дальних кластеров, а не только niagara

## Заметки
- Не стриминг: вторая версия геометрии за ~4000 юнитов
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_init.cpp:1255 `{ &r_lodbias, "r_lodbias", "0", CVAR_ARCHIVE_ND, "added to the model detail level chosen; higher means coarser models" }` / :1339 r_lodscale — LOD только для моделей; в code/rd-vulkan/tr_world.cpp ни одного упоминания LOD и никакой дистанционной второй версии геометрии нет
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: LOD только у моделей (r_lodbias/r_lodscale), второй версии мировой геометрии нет.
- ПРЕДЛОЖЕНИЕ 24.09 (ПРИНЯТО владельцем 24.09), разбор в docs/DF3/DF3-Optimization-vs-Migration.md: УПРОСТИТЬ — LOD генерирует конвертер (meshoptimizer), рантайм выбирает уровень.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по решению владельца о миграции форматов, прежняя формулировка: «Грубый LOD дальних кластеров»
- РЕШЕНИЕ ВЛАДЕЛЬЦА 24.09 («все предложения принимаются»), разбор docs/DF3/DF3-Optimization-vs-Migration.md: упрощена: генерация офлайн.
- 08.12: WLD-02 закрыта (офлайн-кластеры и LOD уже генерируются в level_compile.cpp); зависимость переведена на рендер-кластеры WLD-08.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S — оффлайн meshopt_simplify с замком границ уже написан (tools/convert/mesh_opt.cpp:244); остался выбор LOD-диапазона IBO в WLD-08 (~50 LOC) + включение default lodLevels 2..3.
- 16.12: added DfwSelectClusterLod in tr_dfw_vbo_pack.h + r_worldLodDist (default 4000) and r_lodbias selection in RB_SurfaceDfwCluster, enabled default lodLevels=3 in level_compile.h, covered by TestSelectClusterLod in dfw_vbo_pack_test.
