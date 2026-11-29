---
id: "FND-65"
title: "FS_FetchThreadRelease не зовётся"
status: completed
effort: s
tags: ["fnd", "файлы"]
phase: "1 Фундамент"
completed_at: 2026-10-05
---

## Задача
FS_FetchThreadRelease не зовётся: рабочие потоки держат хэндлы zip старых pk3 после fs_restart и при выходе - LeakSanitizer на 35 из 59 карт (unzOpenInternal <- FS_FetchZipFor)
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/files.cpp:2831,2869
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-16; прогон A2; рабочий ключ C16). Тяжесть: утечка (подтверждена прогоном). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит 91b07b53 (в main, пуш из дерева владельца). thread_local с деструктором закрывает хэндлы zip на выходе каждого потока. Проверено на san: 6 карт доходят до выхода, кадров FS_FetchZipFor в отчётах LeakSanitizer 0 (было на 35 из 59 карт). Гейт: local.sh policy release tests smoke smokejo - зелёный.
- Повтор A2 05.10: FS_FetchZipFor в утечках нет ни на одной карте; осталось 4 записи от openjk_minizip_malloc (z_memman_pc.cpp:455) - разобрать вместе с FND-111.
- 05.10: vjun1 на 6b0f561c+FND-118 дошёл до выхода без записей minizip - хвост проявляется не всегда, следить в полном повторе A2.
