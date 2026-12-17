---
id: "ARC-34"
title: "Ворота на документ без font-family"
status: completed
effort: xs
tags: ["arc", "стенд"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Ворота на документ без font-family: RmlUi не имеет шрифта по умолчанию
- **Источник:** находка 14.09
- **Файл:** assets/rml/*.rml, tools/verify/smoke_headless.sh

## Заметки
- RmlUi печатает «No font face defined. Missing 'font-family' property. On element ...» раз на элемент на кадр и продолжает работать, только текста у этого элемента нет. Так rml/select.rml всю свою жизнь раскладывал коробки без единой цифры, и ни одна полоса этого не поймала: проверка оверлея ищет подсветку под курсором, а это цвет фона, шрифт ему не нужен. У select.rml font-family добавлен (коммит ae176b3). ВОРОТА forbid 'No font face defined' были добавлены тем же коммитом и СНЯТЫ (b6f74ba): они срабатывают, но на чём именно — неизвестно, потому что единственный прогон с именами элементов читал СТАРЫЙ бинарник (гонялся без стадии tests), и его свидетельство недействительно. Держать семь готовых коммитов ради выяснения — не по правилу владельца от 14.09. КАК ЗАКРЫВАТЬ: один прогон smoke с DF3_SMOKE_KEEP_RUN=1 и своим DF3_SMOKE_RUN_ROOT, потом grep -o 'No font face defined.*' run.log | sort | uniq -c — он назовёт элементы и документ. Дописать font-family тем документам, у которых его нет (образец: hud.rml, font-family: franklin-medium), и вернуть forbid. ОСТОРОЖНО, ЛОЖНЫЙ СЛЕД: сообщение «font franklin-medium is missing, drawing it in franklin-regular instead» — это НЕ то же самое и это НОРМА стенда: фикстура возит один шрифт, сборка четыре, и рядом в smoke_headless.sh это прямо написано.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Ворота forbid «No font face defined» сняты b6f74bab и не возвращены; путь документов теперь assets/rml/. Проверить имя семейства в образце (font-family: franklin-medium) после переименования шрифтов в franklin_medium (7ca1185d).
- 17.12: возвращён forbid No font face defined в smoke_headless.sh (все документы assets/rml/ и inline-документы имеют font-family).
