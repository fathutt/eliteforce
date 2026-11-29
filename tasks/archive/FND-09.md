---
id: "FND-09"
title: "assert(0) в G2_Pause_Bone_Anim на cairn_bay (Изгой)"
status: completed
effort: s
tags: ["fnd", "ghoul2"]
phase: "1 Фундамент"
completed_at: 2026-10-05
---

## Задача
assert(0) в G2_Pause_Bone_Anim на cairn_bay (Изгой): пауза анимации кости, которой нет; выяснить, кто зовёт
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/ghoul2/G2_bones.cpp:1098
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R9). Тяжесть: падение в Debug. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- ПОДТВЕРЖДЕНО ПОВТОРОМ A2 05.10 (59 одиночных карт, сборка san на c6e07ce9): assert(0) в G2_Pause_Bone_Anim - cairn_bay и (вероятно, тот же) yavin1b.
- 05.10: yavin1b - другая находка (Stop, а не Pause) - FND-117.
- 05.10: стек под gdb на cairn_bay - CG_General (jo/cgame/cg_ents.cpp:431) ставит на паузу model_root стационарной пушки каждый кадр без стрельбы, анимации на кости ещё нет. Правка - тот же принцип, что FND-117 (пауза того, что не играет, - не ошибка).
- СДЕЛАНО 05.10, коммит a55037a1 (в main): в G2_Pause_Bone_Anim пауза кости без переопределения - тихий qfalse, не assert(0). cairn_bay - 79 с, rc=0, без записей санитайзера. Гейт: policy release tests smoke smokejo smokejocutscene - зелёный.
