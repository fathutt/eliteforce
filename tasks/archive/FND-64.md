---
id: "FND-64"
title: "Com_Error из задачи jobs: в рабочем потоке - terminate, на главном Wait"
status: completed
effort: xs
tags: ["fnd", "ядро"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Com_Error из задачи jobs: в рабочем потоке - terminate, на главном Wait разматывается, пока задачи смотрят в его стек; правило «задачи не бросают» не принуждено
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/jobs.cpp:84,96-116,278
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-15; рабочий ключ C15). Тяжесть: скрытое (latent). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): сжато до XS (JobFn noexcept + debug-assert главного потока в Com_Error до VFS-01).
- 17.12: JobFn и RunGroup помечены noexcept (+ все коллбэки и static_assert в jobs_test), Com_Error проверяет com_mainThreadId через assert.
