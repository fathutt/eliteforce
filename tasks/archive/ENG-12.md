---
id: "ENG-12"
title: "Удалить 17 погашенных трапов и профилирование трапов из постоянного пути"
status: completed
effort: s
tags: ["eng", "клиент"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Удалить 17 погашенных трапов и профилирование трапов из постоянного пути; `VM_Call` без чтения лишних `va_arg`
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #25

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #25: серьёзность важно; зона клиент; доказательство: `cl_cgame.cpp:540-621, 1002-1038`, `vmachine.cpp:35-49` [П]; связано: —.
- 30.11 (REG-CLEAN): добавить VM_DllSyscall (vmachine.cpp:68-85), который имеет тот же va_arg UB (15 аргументов).
- 17.12: Removed 17 retired UI traps from cg_public.h and cl_cgame.cpp, removed always-on trap profiling from CL_CgameSystemCalls, replaced variadic va_arg UB in VM_Call and VM_DllSyscall with fixed-array C++ templates passing CL_CgameSystemCalls directly to dllEntry.
