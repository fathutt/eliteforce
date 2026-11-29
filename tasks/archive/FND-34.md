---
id: "FND-34"
title: "CheckAffect синхронно зовёт TaskManager::Update()"
status: completed
effort: m
tags: ["fnd", "icarus"]
phase: "1 Фундамент"
completed_at: 2026-10-05
---

## Задача
CheckAffect синхронно зовёт TaskManager::Update(): сбрасывает m_count (обходит защиту), чистит внешний m_resident, разыменовывает целевой секвенсор без проверки NULL
- **Источник:** находка 04.10 (аудит)
- **Файл:** Sequencer.cpp:1964-2014; TaskManager.cpp:351-363
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\icarus.md F-06; рабочий ключ I06). Тяжесть: падение/use-after-free. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 05.10: правка c1004\fix34.py - m_resident стал глубиной вложенности (IsResident = глубина > 0), m_count обнуляет только внешний Update, NULL-sequencer в CheckAffect проверяется. Синхронный Update из CheckAffect сохранён (так работает affect), меняется только счёт и признак.
- 05.10: 7cd095b8. m_resident - глубина, а не флаг: runaway-счётчик сбрасывает только внешний Update, IsResident() держится до выхода последнего; CheckAffect не разыменовывает NULL-секвенсер. Гейт: policy release tests smoke smokejo smokesave smokejosave smokescripta/b smokejoscripta/b smokecutscene smokejocutscene - зелёный.
