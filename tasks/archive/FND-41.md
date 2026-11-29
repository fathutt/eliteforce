---
id: "FND-41"
title: "Загрузка ICARUS: счётчики и размеры без проверки (new int[отрицательное])"
status: completed
effort: m
tags: ["fnd", "icarus"]
phase: "1 Фундамент"
completed_at: 2026-10-05
---

## Задача
Загрузка ICARUS: счётчики и размеры без проверки (new int[отрицательное]); неудачный LoadCommand сдвигает поток; TaskManager::Load теряет члены TK_INT/TK_CHAR; Sequencer::Load пропускает NULL и всегда true
- **Источник:** находка 04.10 (аудит)
- **Файл:** IcarusImplementation.cpp:624-660; Sequence.cpp:461-628; TaskManager.cpp:1940-2079
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\icarus.md F-13; saves.md S6; рабочий ключ I13). Тяжесть: падение/неверное после загрузки. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 05.10: правка c1004\fix41.py - CIcarus::BufferBreak (механизм FND-42) и SavedMemberFits; LoadSequences со std::vector и проверкой числа; LoadCommand/TaskManager::Load: размер члена против типа, ноль после строки, неизвестный тип - отказ без утечки; TaskManager::Load читает TK_INT/TK_CHAR/TK_VECTOR_START/TK_EQUALS..; NULL-последовательность и NULL-группа - отказ, а не assert.
- СДЕЛАНО 05.10, коммит e3a9d240 (в main). Гейт: policy release tests smoke smokejo smokesave smokejosave smokereplay smokejoreplay smokesaveleak smokescripta/b smokejoscripta/b - зелёный; «this save is broken» в логе гейта - 0 (честные сейвы не отвергаются). Формат сейва прежний. Проверка подделанным сейвом - шаг C (фаззер).
