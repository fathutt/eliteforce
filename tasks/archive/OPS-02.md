---
id: "OPS-02"
title: "Ежедневный бэкап data/ DF3 по образцу DF1/DF2"
status: completed
effort: s
tags: ["ops", "процесс"]
phase: "8 Процесс"
---

## Задача
Ежедневный бэкап data/ DF3 по образцу DF1/DF2: снимок дерева с жёсткими ссылками на неизменённое, задача Windows, 14 последних
- **Источник:** Слово владельца 04.10
- **Файл:** tools/df3_backup_data.sh (F:\df_remake\tools), temp\df3\backup\data
- **Пачка/находка:** Процесс 04.10
- **Эпик: разбор:** бэкап data/

## Заметки
- ЗАЯВКА ВЛАДЕЛЬЦА 04.10: «начинаем с бэкапа». data/ вне git с 24.09 (DF-Shared-Assets-And-Backlog), у DF1 и DF2 ежедневный снимок есть, у DF3 нет; data/ живёт в двух местах - /root/repo01/red/data (источник, ext4) и зеркало work\df3engine\data.
- СДЕЛАНО 04.10: tools\df3_backup_data.sh (вне репозитория, F:\df_remake\tools), задача Windows «DF3\data backup» ежедневно 04:00, снимки temp\df3\backup\data, 14 последних. Источник /root/repo01/red/data (зеркало в чекауте может отставать). Первый снимок 11799 файлов ~1,1 ГБ 235 с. Второй прогон с rsync -a скопировал все 11799 заново: на drvfs владелец/права не совпадают с ext4, link-dest не связывает - заменено на -rlt; третий прогон - 0 новых, 109 с. Два первых снимка - полные копии (~2,2 ГБ), уйдут ротацией. Записано в SHARED\DF-Shared-Assets-And-Backlog.md «04.10 DF3».
