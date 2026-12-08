---
id: "MEM-05"
title: "Покадровая арена там, где сейчас per-frame new"
status: cancelled
effort: m
tags: ["mem", "ядро"]
phase: "1 Фундамент"
cancelled_at: 2026-12-08
---

## Задача
Покадровая арена там, где сейчас per-frame new: cgame FX и Ghoul2
- **Источник:** роадмап §8.1
- **Источник кода:** ПЕРЕСМОТРЕНО 08.09 без оглядки на легаси: то же: покадровая арена наша, mimalloc (MIT) под ней
- **Эпик: разбор:** аллокаторы

## Заметки
- ПОТОЛОК ОПУЩЕН 21.08. Арены с областями жизни через весь движок - правка почти каждого файла ради того, что наполовину уже есть: R_Hunk_Alloc с h_low сбрасывается на смене карты, backEndData->perFrameMemory уже покадровая арена. Hunk_Alloc в qcommon.h - объявление без определения и БЕЗ ЕДИНОГО ВЫЗОВА, то есть исходная посылка задачи описывала мёртвый код

Перенесено 25.08 из docs/backlog/tasks.tsv, который был вторым реестром и удалён; там эта строка была MEM-01. Номер сменился: MEM-01 в xlsx уже занят другой задачей - это и была причина слияния.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/qcommon/qcommon.h:721 "inline void *Hunk_Alloc( int size, qboolean bZeroIt = qtrue);" - определения нет, единственные упоминания в коде закомментированы (code/rd-vulkan/tr_curve.cpp:447 "/*Hunk_Alloc*/ R_Z_Malloc(...)"); code/rd-vulkan/tr_bsp.cpp:391 "R_Hunk_Alloc( ..., h_low )"; code/rd-vulkan/tr_backend.cpp:988 "backEndData->perFrameMemory->ResetTo( allocMark );"; games/ja/cgame/FxUtil.cpp:420 "CParticle *fx = new CParticle;" - per-frame new в FX на месте.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Посылка пересмотрена 21.08 и верна: per-frame new в FX (FxUtil.cpp теперь общий src/game/common/cgame после ARC-60) и Ghoul2, блокер MEM-04 не снят.
- ПРЕДЛОЖЕНИЕ 24.09 (ПРИНЯТО владельцем 24.09), разбор в docs/DF3/DF3-Optimization-vs-Migration.md: СЖАТЬ — оба адреса (Ghoul2 и FX cgame) уходят с MDL-05 и GPU-01; решать по замеру MEM-04, вероятно закрыть.
- РЕШЕНИЕ ВЛАДЕЛЬЦА 24.09 («все предложения принимаются»), разбор docs/DF3/DF3-Optimization-vs-Migration.md: оба адреса уходят: Ghoul2 — с MDL-05, per-frame new эффектов cgame — с GPU-01/MIG-06. Решать по замеру MEM-04; если после их вычета весомого в кадре нет — закрыть.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»): исключить ghoul2 из скоупа (сносится в MDL-05).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): Ghoul2 удалён (MDL-05), FX per-frame new заменяется SoA-пулом FX-16, ручные арены сняты 08.12, в src/render/vulkan/ ноль per-frame new.
