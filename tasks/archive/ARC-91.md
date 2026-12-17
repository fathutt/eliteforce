---
id: "ARC-91"
title: "Убрать остатки нейминга SP (синглплеер) из кода и интерфейсов"
status: completed
effort: s
tags: ["arc"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Убрать остатки нейминга SP (синглплеер) из кода и интерфейсов
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 06.12: «и замечание по остаткам старого нейминга: вижу, что в коде еще встречается термин SP. я бы его вообще убрал как бессмысленный, учитывая что синглплеер - это единственный тип кампании»
- **Источник кода:** ours

## Заметки
- 06.12: вычистить остатки SP (SinglePlayer) в именах функций, переменных, комментариях и конфигах (например Sys_LoadSPGameDll, openjk_sp.cfg и др.); не путать с SP_ = Spawn в функциях спавна сущностей и .sp = String Package (уходит в FMT-11/D2).
- 17.12: Removed SinglePlayer (SP) naming leftovers: Sys_LoadSPGameDll->Sys_LoadGameDll, tr_sp_exports->tr_exports (RE_SP_*->RE_*), rdsp-vulkan->rd-vulkan, autoexec_sp.cfg->autoexec.cfg, and stale SP comments/refs in engine and tools.
