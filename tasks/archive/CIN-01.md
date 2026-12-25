---
id: "CIN-01"
title: "Перевод 21 пререндерного ролика первой части EF1"
status: completed
effort: l
tags: ["cin", "катсцены"]
phase: "m07-geo-pass"
completed_at: 2026-12-25
---

## Задача
Перевод 21 пререндерного ролика первой части EF1 (intro + 19 космических вставок st_01..st_21) в реалтайм движковые катсцены DF3 с сохранением оригинальных аудиодорожек
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 25.12: «ролики в первой части точно будем переводить на движок, аналогично второй»

## Заметки
- 25.12: Переведены все 21 пререндерных Bink-ролика первой части EF1 (eflogo, intro, st_01..st_21) в реалтайм 3D-катсцены на движке DF3 Vulkan 1.3 (src/asset/ef1_space_cin.{h,cpp}, интеграция в src/client/cl_cin.cpp и full-bleed 16:9/21:9 в cl_scrn.cpp, генератор tools/migrate/ef1_cinematics_gen.py, транспиляция ICARUS SET_VIDEO_PLAY -> cinematic в ef1_icarus.cpp). Извлечены 21/21 оригинальных аудиодорожек (.ogg Vorbis) и сгенерированы 21/21 3D-сценариев cinematics/*.dfscript с реальными моделями USS Voyager, Borg Sphere, обломков, станций и звёздных куполов. Проверено: ef1_space_cin_test (21/21 ASan), 143/143 ctest, 3 живых широкоформатных Vulkan-кадра (st_04, st_11, st_1718, audio=1, 0 утечек Vulkan).
