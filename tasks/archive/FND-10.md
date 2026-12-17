---
id: "FND-10"
title: "t2_wedge: SEGV в рабочем потоке lavapipe (чтение 0x1d0) - вероятно, наши данные"
status: completed
effort: m
tags: ["fnd", "vulkan"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
t2_wedge: SEGV в рабочем потоке lavapipe (чтение 0x1d0) - вероятно, наши данные в команде (класс FIX-22/23, V-01, V-08); повторить с валидацией
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R10). Тяжесть: падение (драйвер). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- ПОДТВЕРЖДЕНО ПОВТОРОМ A2 05.10 (59 одиночных карт, сборка san на c6e07ce9): t2_wedge - то же падение в потоке lavapipe.
- 05.10: повтор на san (a55037a1) - SEGV в потоке lavapipe (T24, создан в vkCreateDevice), верхний кадр - JIT-код без модуля, ни одного нашего кадра. Не чинить вслепую: нужен стенд с символами Mesa или проверка на другом драйвере (стендовая находка, эпик 2 Стенд).
- 30.11 (REG-CLEAN): перенесено в 2-bench (стендовый lavapipe JIT SEGV на t2_wedge), влита BENCH-6. СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да».
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): оставлена M, но шаг 1 (S) — одиночный прогон academy/t2_wedge на текущем main под lavapipe + VK_LAYER_KHRONOS_validation (не проверялся после MDL-05 и правок Vulkan).
- 17.12: Прогнан ja/t2_wedge на текущем san под Xvfb + lavapipe + VK_LAYER_KHRONOS_validation (220+ кадров, повороты, движение, скриншот 2.2 МБ): 0 ошибок валидации, 0 SEGV lavapipe. Попутно найдены и исправлены два реальных бага: (1) Q_irand(1, 0x7fffffff) в tr_WorldEffects.cpp:684 (ассерт max-min < QRAND_MAX и UB при max++), заменён на безопасную сборку 30-битного сида; (2) утечка 40 VMA-аллокаций (20 VBO + 20 IBO, 4976 КБ) при спавне сервера между RE_Shutdown(0,0) и R_Init() — добавлена проверка !tr.inited в EnsureDfoGpuBuffers (tr_dfo.cpp), страхующий vk_release_model_vbo() до memset(tr) в R_Init (tr_init.cpp) и вывод имён живых аллокаций из VMA при ненулевой утечке (vk_allocator.cpp). Итог на t2_wedge: EXIT_CODE=0, 'Vulkan: allocator destroyed with nothing live'.
