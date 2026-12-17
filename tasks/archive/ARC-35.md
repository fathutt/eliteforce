---
id: "ARC-35"
title: "Полосы не выставляют DF3_LOCAL_BUILD_ROOT, и после чистки /tmp любая идёт"
status: completed
effort: xs
tags: ["arc", "стенд"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Полосы не выставляют DF3_LOCAL_BUILD_ROOT, и после чистки /tmp любая идёт холодной или падает
- **Источник:** находка 14.09
- **Файл:** tools/ci/local.sh

## Заметки
- tools/ci/local.sh по умолчанию строит в /tmp/df3-local и сам печатает в шапке лога предупреждение: «/tmp is cleared when the distro restarts, and it takes the dependency clones with it - a cold lane is 1308 s against 97. Set DF3_LOCAL_BUILD_ROOT=/root/jkx-build before running here.» 14.09 это стоило ЛОЖНОГО КРАСНОГО на трёх полосах: /tmp/df3-local исчез, стадия tests упала за 9 секунд на «manifest: /tmp/df3-local/release/base is not a directory» — компиляции вообще не было, — и то же самое утянуло smokejo и smoke. Повтор с DF3_LOCAL_BUILD_ROOT=/root/jkx-build (3 ГБ, уже лежит на риге) дал все четыре EXIT 0 на том же коммите. КАК ЗАКРЫВАТЬ: в tools/ci/local.sh сделать /root/jkx-build (или ${HOME}/jkx-build) значением по умолчанию, а /tmp/df3-local оставить только как явный выбор; предупреждение тогда убрать. ВТОРЫЕ ГРАБЛИ, ТОЖЕ СЮДА: охрана pgrep -af 'tools/ci/local.sh' внутри полосного скрипта видит СВОЮ ЖЕ командную строку, если скрипт запущен командой, содержащей эту подстроку, и аборти́рует. Запускать надо командой без неё.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: local.sh по-прежнему строит в /tmp/df3-local по умолчанию; запись состояния держит «DF3_LOCAL_BUILD_ROOT=/root/jkx-build ВСЕГДА» как ручное правило, а /tmp чистится при каждом перезапуске (22.09 пропали прогоны). Сюда же уместно умолчание DF3_SMOKE_RUN_ROOT (остаток OPS-01).
- 17.12: local.sh и win_cross.sh по умолчанию строят в ${HOME}/df3build (вне CI), DF3_SMOKE_RUN_ROOT по умолчанию ${HOME}/df3work/runs, убрано предупреждение про /tmp.
