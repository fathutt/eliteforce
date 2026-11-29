---
id: "FND-40"
title: "Имена сигналов и групп задач читаются из сейва в char[1024] длиной из сейва"
status: completed
effort: s
tags: ["fnd", "icarus"]
phase: "1 Фундамент"
---

## Задача
Имена сигналов и групп задач читаются из сейва в char[1024] длиной из сейва (= S6 из saves.md)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/{ja,jo}/icarus/IcarusImplementation.cpp:594-651; TaskManager.cpp:2061-2068
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\icarus.md F-12; saves.md S6; рабочий ключ I12). Тяжесть: переполнение стека. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит 96b9ae59 (в main). Строки сигналов (обе игры) и имён task-групп читаются через CIcarus::BufferReadString: длина 1..размер массива, последний байт - ноль, иначе загрузка ICARUS громко отказывает. Гейт: policy release tests smoke smokejo smokesave smokejosave smokereplay smokejoreplay smokesaveleak smokescripta/b smokejoscripta/b smokecutscene smokejocutscene - зелёный.
