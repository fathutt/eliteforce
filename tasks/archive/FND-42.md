---
id: "FND-42"
title: "BufferWrite/BufferRead охранены только assert"
status: completed
effort: s
tags: ["fnd", "icarus"]
phase: "1 Фундамент"
---

## Задача
BufferWrite/BufferRead охранены только assert: запись > 100000 байт переполняет кучу; чтение сверяется с MAX_BUFFER_SIZE, а не с прочитанным чанком
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/{ja,jo}/icarus/IcarusImplementation.cpp:505-885
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\icarus.md F-14; рабочий ключ I14). Тяжесть: порча памяти. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит 96b9ae59 (в main). BufferRead сверяется с размером прочитанного чанка ISEQ (m_ulBufferSize), а не с MAX_BUFFER_SIZE; сбой подкачки чанка и запись больше буфера ставят m_bBufferBroken - читаются нули, Load/Save возвращают false. Формат сейва не менялся. Гейт: policy release tests smoke smokejo smokesave smokejosave smokereplay smokejoreplay smokesaveleak smokescripta/b smokejoscripta/b smokecutscene smokejocutscene - зелёный.
