---
id: "FND-35"
title: "Освобождение сущности с идущим скриптом"
status: completed
effort: m
tags: ["fnd", "icarus"]
phase: "1 Фундамент"
completed_at: 2026-10-05
---

## Задача
Освобождение сущности с идущим скриптом: в JO нет проверки IsResident (UAF); в JA сиротский секвенсор сохраняется и на загрузке привязывается к тому, кто занял слот
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/jo/icarus/IcarusImplementation.cpp:230-259,910-922; Sequencer.cpp:2571
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\icarus.md F-07; рабочий ключ I07). Тяжесть: use-after-free. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 05.10: начато. План (c1004/fix35.py): DeleteIcarusID при резидентном менеджере убирает sequencer из m_sequencers и карты, CTaskManager::Orphan() останавливает Go, освобождение откладывается в CIcarus::m_doomed до конца CIcarus::Update (ReapDoomed), остаток - в CIcarus::Free. Одинаково в обеих играх (JO раньше освобождал под исполняющимся кодом, JA отказывал и оставлял сироту).
- 05.10: 941f98de. Резидентный sequencer при удалении сущности уходит из m_sequencers и карты, менеджер сиротеет (Go больше ничего не исполняет), освобождение - в конце CIcarus::Update (ReapDoomed), остаток - в CIcarus::Free; одинаково в обеих играх. Отказ Академии в логах A2 не встречался ни разу. Гейт: policy release tests smoke smokejo smokesave smokejosave smokereplay smokejoreplay smokescripta/b smokejoscripta/b smokecutscene smokejocutscene - зелёный.
