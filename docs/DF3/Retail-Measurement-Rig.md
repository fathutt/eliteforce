# Ретейл-замеры через /mnt/c завышены в 2.4 раза

Дата: 02.09.2026. Дерево `8490eb5`, карта `t1_sour`, JKA, прогон тёплый.

## Что случилось

Все `loadcost*.sh` и `retail*.sh` подкладывают ретейл в прогон так:

```sh
cp -rsf /mnt/c/Users/ofits/Downloads/jkx/retail/jka/GameData/base/assets0/. "$RUN/base/"
```

`-s` — это СИМВОЛИЧЕСКИЕ ссылки, и цель у них на виндовом диске. Значит каждый
`open`, `read` и `close` движка идёт через 9p-мост WSL.

## Числа

Один и тот же бинарник, одна карта, одно дерево:

| | через `/mnt/c` | с линуксового диска |
|---|---|---|
| file reads (1376 файлов, 100.1 МБ) | 5305 мс | **62 мс** |
| — search (успешное открытие) | 3664 мс | — |
| — not found (14298 промахов) | 82 мс | — |
| — read (inflate) | 651 мс | — |
| — close | 986 мс | — |
| image decode (708 картинок) | 3542 мс | **894 мс** |
| image prepare (714 картинок, 5175 мипов) | 162 мс | 176 мс |
| cgame traps | 5936 мс | **3232 мс** |
| register model (755) | 2108 мс | 911 мс |
| load world map | 1161 мс | 832 мс |
| update screen (131) | 588 мс | 623 мс |
| register shader (432) | 1063 мс | 494 мс |
| register skin (6) | 332 мс | 167 мс |
| register shader nomip (108) | 493 мс | 144 мс |
| **загрузка целиком** | **9635 мс** | **4060 мс** |

2.7 мс на открытие одного файла и 0.7 мс на закрытие — против 45 микросекунд на
весь читаемый файл на ext4.

## Почему это хуже, чем просто «в 2.4 раза»

Завышение НЕРАВНОМЕРНОЕ. Что трогает файлы — раздувается, что не трогает —
стоит на месте. `update screen` был четвёртой статьёй трапов и стал второй, не
сдвинувшись ни на миллисекунду. Любой РЕЙТИНГ, снятый с таких прогонов, надо
перечитывать заново, а не делить на 2.4.

## Что это стоило

День на «декод картинок — 37% загрузки, надо в потоки». Он 20%. Поверх кривого
числа было обдумано три дизайна: пул на вызов регистрации, пул на мипы и DXT, и
DEP-13 (SIMD в libjpeg-turbo). Последний был в одной команде от того, чтобы его
начали писать — вендорить рукописный ассемблер и заводить NASM в линуксовую и в
кросс-сборку ради полусекунды, которой там нет.

## Правило

Записано в шапку `CLAUDE.md`. Ретейл для замера копируется на линуксовый диск
один раз (`/root/jkxretail`, 1.8 ГБ, копия кешируется), и линкуется уже оттуда.
`loadcost12.sh` это делает и проверяет свободное место. Замер против `/mnt/c` —
это не замер движка.

## Настоящая картина загрузки (4060 мс)

```
load phase    64 ms  clearing the last level
load phase    20 ms  reading the collision tree
load phase    70 ms  starting the gamecode and spawning entities
load phase    22 ms  settling the first frames
load phase   276 ms  baseline and connecting the client
load phase  3600 ms  starting cgame
load phase     8 ms  uploading images and paging memory in
load total  4060 ms

cgame traps: 3232 ms
  register model          911 ms / 755
  load world map          832 ms / 1
  update screen           623 ms / 131
  register shader         494 ms / 432
  register skin           167 ms / 6
  register shader nomip   144 ms / 108
  register font             9 ms / 2

image decode: 708 file(s), 894 ms  (из них чтение ~62 мс)
image prepare: 714 picture(s), 176 ms, 5175 mip level(s), 0 compressed
file reads: 1376 file(s), 62 ms, 100.1 MB; 14298 miss(es)
```

Декод — 830 мс из 4060, то есть 20%. Загрузочный экран — 623 мс на 131 кадр,
4.8 мс на кадр, 15% загрузки, и он рисуется ради того, чтобы показать полоску.
