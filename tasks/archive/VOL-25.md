---
id: "VOL-25"
title: "Лучи Outcast: их рисует не геометрия, а стена и эффект"
status: cancelled
effort: m
tags: ["vol", "туман"]
---

## Задача
Лучи Outcast: их рисует не геометрия, а стена и эффект
- **Блокер:** VOL-09
- **Источник:** находка 21.08
- **Источник кода:** ПОГЛОЩЕНА 08.09: «лучи рисует стена и эффект» — описание ретейлового приёма. С VOL-27 (фроксельный объём по каскадам солнца) луч получается из света, а короба уже гасит VOL-10

## Заметки
- lightshaft/u_shaftwall запечены в текстуру стены; env/light_cone.efx - цилиндр из FX. Ни то, ни другое не снимается r_fakeLightVolumes

Перенесено 25.08 из docs/backlog/tasks.tsv, который был вторым реестром и удалён; там эта строка была VOL-20. Номер сменился: VOL-20 в xlsx уже занят другой задачей - это и была причина слияния.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_shader.cpp:4671 "painted into the wall textures/nar_hideout/lightshaft, lightshaft2 and textures/bespin/u_shaftwall are LIGHTMAPPED surfaces with an additive glow layer on top"; :4676 "an effect effects/env/light_cone.efx is a Cylinder primitive ... It comes from the FX scheduler, never through here."; снять их нечем: code/rd-vulkan/tr_main.cpp:1563 `if ( shader->fakeLightVolume && !r_fakeLightVolumes->integer ) {` - отсев только по материалу. docs/backlog/tasks.tsv действительно нет: каталога docs/ в дереве не существует.
