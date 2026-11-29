---
id: "LOAD-14"
title: "Кеш моделей выбрасывался между серверным и клиентским проходом регистрации"
status: completed
effort: m
tags: ["load", "загрузка"]
---

## Задача
Кеш моделей выбрасывался между серверным и клиентским проходом регистрации
- **Источник:** находка 04.09
- **Файл:** code/rd-vulkan/tr_model.cpp, code/rd-vulkan/tr_cache.cpp, code/qcommon/files.cpp

## Заметки
- НАЙДЕНО 04.09 при разборе 'read 244 ms'. Разбивка (603ddcf): 'of which 256 ms over 100.8 MB in packs, 3 ms over 10.8 MB loose' - то есть inflate, четверть загрузки. ПЕРЕД тем как менять декомпрессор, спросили, нужна ли работа вообще (5c98f7c): 'repeats 279 file(s) read again, 20.8 MB' на t1_sour и '31 file(s), 15.1 MB' на t1_rail. Имена (3e53f04): каждый player .glm ровно дважды, и models/players/_humanoid/_humanoid.gla, 11.5 МБ, дважды. ПРИЧИНА (10f9404, счётчик на DeleteAll): 'cache drop emptied 3 time(s), 26 entr(ies) dropped, 18.0 MB'. R_ModelInit звал CModelCache->DeleteAll, а R_ModelInit достигается ДВАЖДЫ за загрузку - через R_SVModelInit для серверного прохода регистрации и через R_Init для клиентского. Дисковый кеш выбрасывался между ними. ЛЕЧЕНИЕ (4153b07): R_ModelInit сносит только таблицу хендлов (это индексы в tr.models, который действительно сброшен), а дисковые образы остаются - в них ничто не указывает в хунк, и механика переиспользования через StoreShaderRequest/AllocateShaders уже написана и уже вызывается. Она показывала 'shaders 0 ms over 0 call(s) in 0 replay(s)' каждый прогон именно потому, что кешу не давали ответить; теперь 21 и 117 повторов. Время жизни не потеряно: C_LevelLoadEnd вызывает LevelLoadEnd(qfalse), который выбрасывает всё, не использованное на текущем уровне. РЕЗУЛЬТАТ: t1_sour 1021 -> 960 мс, чтение файлов 101.8 -> 85.2 МБ и 267 -> 215 мс, повторы 20.8 -> 4.2 МБ; t1_rail 1211 -> 1103 мс, чтение 76.3 -> 45.2 МБ и 247 -> 142 мс, повторы 15.1 -> 0.0 МБ; register model 333 -> 238 и 360 -> 141 мс. ВОРОТА ШИРЕ ОБЫЧНОГО, потому что путь повтора не исполнялся никогда: policy, release, windows плюс smokejo, smokesave, smokejosave, smokemenumodel, smokepbrchar, smokelimbs - все зелёные, кадры A/B идентичны. БЫСТРЫЙ ДЕКОМПРЕССОР НЕ ПОНАДОБИЛСЯ.
