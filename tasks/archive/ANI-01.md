---
id: "ANI-01"
title: "cg.frameInterpolation как коэффициент сглаживания -> 1-exp(-dt/tau)"
status: completed
effort: m
tags: ["ani", "анимация"]
---

## Задача
cg.frameInterpolation как коэффициент сглаживания -> 1-exp(-dt/tau)
- **§:** 3
- **Блокер:** железо
- **Источник:** гипотеза

## Заметки
- Подозреваемый №2, совпадает с наблюдением
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Функция 1-exp(-dt/tau) уже написана и разведена по всем call site'ам в обеих играх (ja: 1953, 2045, 2509, 3124, 5368, 5563; jo: 1794, 1886, 2076, 2455). Строку можно закрывать: блокер "железо" был нужен только для подтверждения симптома, а сам код уже переписан. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_players.cpp:67-73 — "static float CG_SmoothFactor( float tauMsec ) { if ( tauMsec <= 0.0f ) return 1.0f; return 1.0f - expf( -(float)cg.frametime / tauMsec ); }"; комментарий на :54-56 — "four places below used cg.frameInterpolation as if it were one, and it is not". Тот же код в games/jo/cgame/cg_players.cpp:1596-1603.
