---
id: "ICA-09"
title: "Переключить рантайм и смоки на .dfscript и снести ICARUS (-12.7k)"
status: completed
effort: m
tags: ["ica", "icarus"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Переключить рантайм и смоки (smokescript*, smokecutscene*) на .dfscript VM (ICA-11) и мигрированные скрипты (ICA-12), снести src/game/*/icarus/, q3_icarus_*, g_ICARUS, Q3_Registers (-12.7k LOC) и make_test_ibi.py
- **Источник:** Слово владельца 28.10 (DFSCRIPT-01)
- **Пачка/находка:** dfscript 28.10

## Заметки
- СЛОВО ВЛАДЕЛЬЦА 28.10 (сессии DF2, записка temp/df3/from-df2-28-10.md): «объединить все три языка (прото-cog, cog, icarus) в единый язык трех игр»; «по расширению можно вообще поставить .dfscript»; «cog действительно остается, просто эволюционирует и сливается с icarus»; документы docs/SHARED/DF-Shared-Script.md и DF-Shared-Game-Description.md утверждены («все принимаю»), свод DFSCRIPT-01.
- СЛОВО ВЛАДЕЛЬЦА 28.10: «ретейловых расширений не останется в принципе. .dfscript и будет везде .dfscript. Другой вопрос, должен ли движок его компилировать или минифицировать и когда он должен это делать. В df3 вообще планировали отказаться от прекомпиляции»; «да, записывай» — решено (DF-Shared-Script-Fit.md §J, Formats 28.10): в данных и поставке только .dfscript, .ibi нет; движок компилирует .dfscript при загрузке уровня в блоки ICARUS в памяти; без минификации; дисковый кеш — только по замеру.
- Из записки DF2: код только в on событие { } и fn имя(...) { } с ;; из ICARUS — wait, task, signal/wait_signal, affect сущность { }, камера — глаголами профиля; объявления строками param/state/const/local (DF-Shared-Script.md §2а); машина исполнения своя (ICARUS остаётся); инструменты для сверки — tools/verify/make_test_ibi.py, read_ibi.py; заголовок .ibi на 32/64 бит различается (находка OpenJK-Tools). DF2 идёт первым (разборщик и проверка). Связано: ICA-08, AUD-05, FND-32/33/36/37/38/43/45/48. Делать после сведения ARC-03.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «предлагаю пересмотреть в сторону более чистого решения» / «подтверждаю, погнали»): пересмотр решения 28.10. Вместо компиляции в блоки старой ICARUS VM портируем общий парсер dfscript_code.{h,cpp} из DF2, пишем чистую корутинную VM (~1-1.5k строк: wait с переносом остатка int64 мкс, task/dowait, signal/wait_signal, affect insert/flush, файл:строка, лимиты рекурсии и проверка типов из снятых ICA-02/03, FND-30..49, AUD-05), переводим .ibi -> .dfscript и полностью удаляем 10 270 строк src/game/{ja,jo,common}/icarus/. На D1 старый ICARUS доезжает без правок.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «7. бьем и расширяем»): актуализировано по решению 08.12 (ICARUS под снос) и разбито на 4 среза: ICA-10 (M, грамматика) -> ICA-11 (L, корутинная VM) + ICA-12 (M, мигратор 2 376 .ibi) -> ICA-09 (M, переключение и снос ICARUS).
- 13.12: рантайм JA+JO, сейв (DF3_SAVE_FORMAT_VERSION 30->31) и все 18 скрипт-фикстур в smoke_headless.sh переключены на .dfscript VM; снесены src/game/*/icarus/, q3_icarus_*, g_ICARUS*, Q3_Registers*, make_test_ibi.py, read_ibi.py (-14.3k LOC); 18-ступенчатый гейт PASS, san ctest 73/73 PASS, живые san --null-gpu ja/yavin1b и jo/kejim_post rc=0 (0 ASan/LSan/UBSan), commit bcc56228
