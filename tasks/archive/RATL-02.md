---
id: "RATL-02"
title: "RATL (src/core/ratl): pool_vs::alloc_low/full, stack_vs push, ratl_common"
status: completed
effort: s
tags: ["ratl", "библиотеки"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
RATL (src/core/ratl): pool_vs::alloc_low/full, stack_vs push, ratl_common set_bit/clear_bit — громкий отказ вместо assert в релизе; незащищённые вызывающие после RATL-09: src/core/ragl/graph_vs.h:688, src/game/ja/game/AI_HazardTrooper.cpp:280 (номера перемерить)
- **Источник:** чтение кода 13.09
- **Файл:** src/core/ratl/pool_vs.h; src/core/ratl/stack_vs.h; src/core/ratl/ratl_common.h; src/game/common/sim/AI_HazardTrooper.cpp
- **Пачка/находка:** чтение RATL 13.09
- **Источник кода:** ПРОВЕРЕНО: нет. Либо ставить громкий отказ вместо assert, либо снимать вопрос вместе с NAV-01.
- **Эпик: разбор:** падения: assert в релизе

## Заметки
- НАЙДЕНО 13.09. Ни один контейнер RATL не проверяет границы иначе как assert, то есть в релизе (NDEBUG определён везде, кроме Debug — см. tools/ci/local.sh:1134) проверок нет вовсе. Три пути ведут не к чтению мусора, а к ПОРЧЕ ПАМЯТИ: (1) pool_vs.h:92-98 alloc_low() — «assert(mSize<CAPACITY); assert(!mUsed[mFree.top()]); int NextIndex = mFree.top();»: на полном пуле очередь свободных пуста, top() отдаёт уже занятый индекс, и два владельца получают один слот; mSize перескакивает CAPACITY, а full() сравнивает на равенство (pool_vs.h:134 «return (mSize==CAPACITY);») и больше никогда не сработает. (2) stack_vs.h:133 «mData.construct(mSize,v);» — запись в элемент [CAPACITY]. (3) ratl_common.h:361 «mV[i>>BITS_SHIFT] |= (1<<(i&BITS_AND));» — индекс слова не ограничен ARRAY_SIZE, set_bit/clear_bit пишут за пределы mV. НЕЗАЩИЩЁННЫЕ ВЫЗЫВАЮЩИЕ, найденные глазами: code/ragl/graph_triangulate.h:274, :553, :609 и code/ragl/graph_vs.h:688 зовут alloc() без предварительного full(); games/ja/game/AI_HazardTrooper.cpp:280 проверяет full() ТОЛЬКО внутри assert. Остальные (hfile.cpp:105, graph_vs.h:749, g_navigator.cpp:2836, kdtree_vs.h:101) проверяют честно. ВАЖНО: почти все незащищённые сидят в триангуляции навигационной сетки, то есть в том самом коде, который заменяет NAV-01.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Три из четырёх незащищённых вызывающих — в graph_triangulate.h, а он удалён (RATL-09, дерево: [удалён]); контейнеры переехали в src/core/ratl. Предмет (голый assert в релизе) жив. ПРАВКА: Новая формулировка: «RATL (src/core/ratl): pool_vs::alloc_low/full, stack_vs push, ratl_common set_bit/clear_bit — громкий отказ вместо assert в релизе; незащищённые вызывающие после RATL-09: src/core/ragl/graph_vs.h:688, src/game/ja/game/AI_HazardTrooper.cpp:280 (номера перемерить)».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «RATL: все проверки границ — голый assert, и в релизе переполнение контейнера портит память молча»
- 30.11 (REG-CLEAN): добавить src/core/ratl/grid_vs.h:192-199 (деление на 0.0f -> mData[INT_MIN], корень падения smokenav BEN-107).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S — grid_vs.h / BEN-107 уже починены (91675c17); остались loud-fail проверки в 3 хедерах RATL + AI_HazardTrooper.cpp:280 + ctest.
- 17.12: Added release-active ratl::bounds_fail in pool_vs::alloc_low/full, stack_vs::push/pop/top, and bits_base::set_bit/clear_bit/mark_bit/operator[], guarded AI_HazardTrooper::AddActor; verified under NDEBUG in ratl_bounds_test.
