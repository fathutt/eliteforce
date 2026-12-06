---
id: "FND-96"
title: "SNDDMA_Activate и поток OpenAL"
status: completed
effort: s
tags: ["fnd", "звук"]
phase: "1 Фундамент"
completed_at: 2026-12-06
---

## Задача
SNDDMA_Activate и поток OpenAL: пауза берётся без мьютекса
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/platform/openal/al_sound.cpp:157-166,416-430
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\client.md 12; рабочий ключ K12). Тяжесть: гонка. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 30.11 (REG-CLEAN, влито FND-97): починить оба data race в al_sound.cpp (al_source + atomic dmapos) и добавить SNDDMA_Shutdown() на Sys_Error/Sys_Exit (убирает std::terminate и UAF dma.buffer).
- 06.12: закрыто в пачке FIX-AUDIT-2 (с влитой FND-97), commit e1fa67bd (std::atomic<int> dmapos acquire/release, al_ringMutex в SNDDMA_Activate, идемпотентный SNDDMA_Shutdown с разблокировкой al_painting перед join и вызовом из Sys_Exit; двойной snd_restart на san rc=0).
