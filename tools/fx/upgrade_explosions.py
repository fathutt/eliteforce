#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================

"""FX-20: Upgrade retail 7-frame orange-sprite explosion .dfscript files in data/{ja,jo}/effect/
to 5 distinct DF3 archetypes using 8x8 flipbooks, blackbody cooling, volume-shaded smoke
with core inner-glow, velocity sparks, shockwave rings, and Jolt debris bursts.

Preserves all original `type: sound` and `type: decal` primitives from each file.
"""

from __future__ import annotations

import os
import re
import sys
from pathlib import Path


def extract_preserved_blocks(text: str) -> tuple[str | None, list[str]]:
    """Extract repeat_delay and any sound/decal primitive blocks from an existing effect .dfscript."""
    repeat_delay = None
    m = re.search(r"^\s*repeat_delay:\s*(\d+)\s*$", text, re.M)
    if m:
        repeat_delay = m.group(1)

    preserved: list[str] = []
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        if re.match(r"^\s*prim_\d+\s*\{\s*$", lines[i]):
            depth = 1
            block = [lines[i]]
            i += 1
            while i < len(lines) and depth > 0:
                ln = lines[i]
                depth += ln.count("{") - ln.count("}")
                block.append(ln)
                i += 1
            joined = "\n".join(block)
            if re.search(r"^\s*type:\s*(sound|decal)\s*$", joined, re.M | re.I):
                # Strip outer prim_N header/footer; re-index cleanly when emitting
                inner = block[1:-1]
                preserved.append("\n".join(inner))
            continue
        i += 1
    return repeat_delay, preserved


def make_pyro_prims(scale: float, debris_mat: str, debris_count: tuple[int, int]) -> list[str]:
    s = scale
    f_start = (round(12 * s, 1), round(22 * s, 1))
    f_end = (round(52 * s, 1), round(76 * s, 1))
    s_start = (round(18 * s, 1), round(28 * s, 1))
    s_end = (round(68 * s, 1), round(105 * s, 1))
    flash_end = round(72 * s, 1)
    org_r = round(14 * s, 1)
    light_r = round(360 * s, 1)
    shake_r = round(320 * s, 1)
    d_rad = round(56 * s, 1)

    return [
        # 1. Brief HDR core flash (0..130ms)
        f"""\t\ttype: particle
\t\tname: CoreFlash
\t\tcount: 1
\t\tlife: 110, 145
\t\torigin: (4, 0, 0)
\t\trotation: 0, 360
\t\trgb {{
\t\t\tstart: (1.0, 0.92, 0.72)
\t\t\tend: (1.0, 0.55, 0.18)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 0.95
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(18 * s, 1)}
\t\t\tend: {flash_end}
\t\t\tflags: linear
\t\t}}
\t\temissive: 2.8
\t\tsoft_distance: 20
\t\tmaterials: gfx/exp/df3_flash""",
        # 2. Primary 8x8 blackbody turbulent fireball
        f"""\t\ttype: particle
\t\tname: FireballCore
\t\tcount: 3, 4
\t\tlife: 620, 920
\t\tdelay: 0, 90
\t\torigin: (2, {-org_r}, {-org_r}), ({round(16 * s, 1)}, {org_r}, {org_r})
\t\trotation: 0, 360
\t\trotation_delta: -6, 6
\t\tvelocity: (10, {-round(24 * s, 1)}, {-round(24 * s, 1)}), ({round(35 * s, 1)}, {round(24 * s, 1)}, {round(24 * s, 1)})
\t\tgravity: 12, 32
\t\talpha {{
\t\t\tstart: 0.95
\t\t\tend: 0.0
\t\t\tparm: 55, 72
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {f_start[0]}, {f_start[1]}
\t\t\tend: {f_end[0]}, {f_end[1]}
\t\t\tparm: 20, 35
\t\t\tflags: linear, clamp
\t\t}}
\t\tflipbook: (8, 8, 42)
\t\terosion: 0.04, 0.90
\t\tdistortion: 0.025
\t\temissive: 2.3
\t\tblackbody: 1.0
\t\tsoft_distance: 24
\t\tmaterials: gfx/exp/df3_fireball
\t\tflags: use_alpha""",
        # 3. Volume-shaded dark smoke plume with decaying warm internal illumination
        f"""\t\ttype: particle
\t\tname: SmokePlume
\t\tcount: 5, 7
\t\tlife: 1650, 2600
\t\tdelay: 110, 320
\t\tcull_range: 1600
\t\torigin: (6, {-round(org_r * 1.4, 1)}, {-round(org_r * 1.4, 1)}), ({round(24 * s, 1)}, {round(org_r * 1.4, 1)}, {round(org_r * 1.4, 1)})
\t\trotation: 0, 360
\t\trotation_delta: -5, 5
\t\tvelocity: (12, {-round(32 * s, 1)}, {-round(32 * s, 1)}), ({round(42 * s, 1)}, {round(32 * s, 1)}, {round(32 * s, 1)})
\t\tgravity: 14, 34
\t\trgb {{
\t\t\tstart: (0.28, 0.25, 0.22)
\t\t\tend: (0.14, 0.14, 0.15)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 0.72, 0.86
\t\t\tend: 0.0
\t\t\tparm: 48, 68
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {s_start[0]}, {s_start[1]}
\t\t\tend: {s_end[0]}, {s_end[1]}
\t\t\tflags: linear
\t\t}}
\t\tflipbook: (8, 8, 22)
\t\tinner_glow: 1.15, 0.0
\t\tsoft_distance: 28
\t\tmaterials: gfx/exp/df3_smoke
\t\tflags: use_alpha""",
        # 4. Velocity-stretched incandescent sparks
        f"""\t\ttype: tail
\t\tname: BlastSparks
\t\tcount: 10, 14
\t\tlife: 320, 680
\t\tcull_range: 1100
\t\torigin: (2, -6, -6), (10, 6, 6)
\t\tvelocity: (90, -240, -240), (340, 240, 240)
\t\tgravity: -420, -640
\t\tbounce: 0.35
\t\trgb {{
\t\t\tstart: (1.0, 0.86, 0.48)
\t\t\tend: (1.0, 0.32, 0.05)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tparm: 65
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: 1.6, 2.6
\t\t\tend: 0.4, 0.8
\t\t\tflags: linear
\t\t}}
\t\tlength {{
\t\t\tstart: 14, 26
\t\t\tend: 4, 8
\t\t\tflags: linear
\t\t}}
\t\temissive: 2.6
\t\tmaterials: gfx/exp/df3_spark
\t\tflags: use_physics""",
        # 5. Dynamic blast light
        f"""\t\ttype: light
\t\tname: BlastLight
\t\tlife: 340
\t\trgb {{
\t\t\tstart: (1.0, 0.72, 0.36)
\t\t\tend: (0.85, 0.30, 0.05)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}}
\t\tsize {{
\t\t\tstart: {light_r}
\t\t\tend: 40
\t\t\tflags: linear
\t\t}}""",
        # 6. Camera shake
        f"""\t\ttype: camera_shake
\t\tname: BlastShake
\t\tlife: 420, 620
\t\tbounce: {round(1.4 * s, 1)}, {round(2.4 * s, 1)}
\t\tradius: {shake_r}""",
        # 7. Jolt 3D debris burst (DF3+ profile only; automatically stripped on DF1/DF2)
        f"""\t\ttype: debris
\t\tname: BlastDebris
\t\tmin_profile: df3
\t\tcount: {debris_count[0]}, {debris_count[1]}
\t\tdebris_material: {debris_mat}
\t\tdebris_radius: {d_rad}
\t\tdebris_intensity: {round(min(2.0, 0.85 * s), 2)}
\t\tdebris_hot_embers: 1""",
    ]


def make_thermal_prims() -> list[str]:
    return [
        # 1. Blinding white-amber thermal flash
        """\t\ttype: particle
\t\tname: ThermalFlash
\t\tcount: 1
\t\tlife: 140, 180
\t\torigin: (6, 0, 0)
\t\trotation: 0, 360
\t\trgb {
\t\t\tstart: (1.0, 0.96, 0.88)
\t\t\tend: (0.75, 0.88, 1.0)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}
\t\tsize {
\t\t\tstart: 22
\t\t\tend: 115
\t\t\tflags: linear
\t\t}
\t\temissive: 3.4
\t\tsoft_distance: 22
\t\tmaterials: gfx/exp/df3_flash""",
        # 2. Crisp expanding shockwave ring (surface-aligned)
        """\t\ttype: oriented_particle
\t\tname: ThermalShockwaveRing
\t\tcount: 1
\t\tlife: 320
\t\torigin: (6, 0, 0)
\t\trotation: 0, 360
\t\trgb {
\t\t\tstart: (1.0, 0.88, 0.65)
\t\t\tend: (0.45, 0.72, 1.0)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 0.95
\t\t\tend: 0.0
\t\t\tparm: 40
\t\t\tflags: linear, nonlinear
\t\t}
\t\tsize {
\t\t\tstart: 10
\t\t\tend: 155
\t\t\tflags: linear
\t\t}
\t\temissive: 2.8
\t\tsoft_distance: 18
\t\tmaterials: gfx/exp/df3_shockwave""",
        # 3. Spherical shockwave halo facing camera
        """\t\ttype: particle
\t\tname: ThermalShockwaveSphere
\t\tcount: 1
\t\tlife: 280
\t\torigin: (6, 0, 0)
\t\trotation: 0, 360
\t\trgb {
\t\t\tstart: (1.0, 0.92, 0.74)
\t\t\tend: (0.55, 0.78, 1.0)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 0.80
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}
\t\tsize {
\t\t\tstart: 12
\t\t\tend: 135
\t\t\tflags: linear
\t\t}
\t\temissive: 2.4
\t\tsoft_distance: 20
\t\tmaterials: gfx/exp/df3_shockwave""",
        # 4. Short superheated thermal core (fast 8x8 flipbook, clean dissipation)
        """\t\ttype: particle
\t\tname: ThermalCore
\t\tcount: 2, 3
\t\tlife: 440, 580
\t\torigin: (4, -8, -8), (12, 8, 8)
\t\trotation: 0, 360
\t\trotation_delta: -12, 12
\t\tvelocity: (15, -20, -20), (35, 20, 20)
\t\trgb {
\t\t\tstart: (1.0, 0.94, 0.80)
\t\t\tend: (1.0, 0.55, 0.22)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 0.95
\t\t\tend: 0.0
\t\t\tparm: 45
\t\t\tflags: linear, nonlinear
\t\t}
\t\tsize {
\t\t\tstart: 18, 24
\t\t\tend: 72, 92
\t\t\tflags: linear
\t\t}
\t\tflipbook: (8, 8, 56)
\t\terosion: 0.05, 0.95
\t\tdistortion: 0.03
\t\temissive: 3.1
\t\tblackbody: 1.0
\t\tsoft_distance: 24
\t\tmaterials: gfx/exp/df3_fireball_add""",
        # 5. Light vapor/haze (thermal detonators leave sharp heat vapor, not heavy oil soot)
        """\t\ttype: particle
\t\tname: ThermalVapor
\t\tcount: 4
\t\tlife: 1100, 1650
\t\tdelay: 80, 180
\t\torigin: (6, -18, -18), (18, 18, 18)
\t\trotation: 0, 360
\t\trotation_delta: -8, 8
\t\tvelocity: (15, -28, -28), (35, 28, 28)
\t\tgravity: 12, 28
\t\trgb {
\t\t\tstart: (0.58, 0.55, 0.52)
\t\t\tend: (0.28, 0.30, 0.34)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 0.45, 0.58
\t\t\tend: 0.0
\t\t\tparm: 45
\t\t\tflags: linear, nonlinear
\t\t}
\t\tsize {
\t\t\tstart: 16, 22
\t\t\tend: 66, 88
\t\t\tflags: linear
\t\t}
\t\tflipbook: (8, 8, 28)
\t\tinner_glow: 0.85, 0.0
\t\tsoft_distance: 26
\t\tmaterials: gfx/exp/df3_smoke
\t\tflags: use_alpha""",
        # 6. Sharp thermal light
        """\t\ttype: light
\t\tname: ThermalLight
\t\tlife: 280
\t\trgb {
\t\t\tstart: (1.0, 0.92, 0.78)
\t\t\tend: (0.6, 0.75, 1.0)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}
\t\tsize {
\t\t\tstart: 520
\t\t\tend: 80
\t\t\tflags: linear
\t\t}""",
        """\t\ttype: camera_shake
\t\tname: ThermalShake
\t\tlife: 500, 750
\t\tbounce: 2.2, 3.6
\t\tradius: 420""",
        """\t\ttype: debris
\t\tname: ThermalDebris
\t\tmin_profile: df3
\t\tcount: 6, 9
\t\tdebris_material: rock
\t\tdebris_radius: 72
\t\tdebris_intensity: 1.25
\t\tdebris_hot_embers: 1""",
    ]


def make_droid_elec_prims(scale: float = 1.0) -> list[str]:
    s = scale
    return [
        # 1. Cyan-white electrical arc flash
        f"""\t\ttype: particle
\t\tname: ArcFlash
\t\tcount: 1
\t\tlife: 110, 150
\t\torigin: (4, 0, 0)
\t\trotation: 0, 360
\t\trgb {{
\t\t\tstart: (0.82, 0.94, 1.0)
\t\t\tend: (0.32, 0.62, 1.0)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 0.95
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(14 * s, 1)}
\t\t\tend: {round(68 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\temissive: 3.0
\t\tsoft_distance: 18
\t\tmaterials: gfx/exp/df3_flash""",
        # 2. Compact hot fire pop (short, mechanical)
        f"""\t\ttype: particle
\t\tname: MechFirePop
\t\tcount: 2, 3
\t\tlife: 480, 680
\t\tdelay: 0, 70
\t\torigin: (2, {-round(10 * s, 1)}, {-round(10 * s, 1)}), ({round(12 * s, 1)}, {round(10 * s, 1)}, {round(10 * s, 1)})
\t\trotation: 0, 360
\t\trotation_delta: -8, 8
\t\tvelocity: (8, -18, -18), (24, 18, 18)
\t\tgravity: 10, 24
\t\talpha {{
\t\t\tstart: 0.92
\t\t\tend: 0.0
\t\t\tparm: 50, 68
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(10 * s, 1)}, {round(16 * s, 1)}
\t\t\tend: {round(38 * s, 1)}, {round(54 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\tflipbook: (8, 8, 48)
\t\terosion: 0.08, 0.92
\t\tdistortion: 0.02
\t\temissive: 2.2
\t\tblackbody: 1.0
\t\tsoft_distance: 20
\t\tmaterials: gfx/exp/df3_fireball
\t\tflags: use_alpha""",
        # 3. Heavy shower of bouncing golden electrical sparks
        """\t\ttype: tail
\t\tname: ElecSparkShower
\t\tcount: 16, 22
\t\tlife: 420, 900
\t\tcull_range: 1200
\t\torigin: (0, -8, -8), (8, 8, 8)
\t\tvelocity: (70, -260, -260), (320, 260, 260)
\t\tgravity: -460, -680
\t\tbounce: 0.45
\t\trgb {
\t\t\tstart: (1.0, 0.94, 0.65)
\t\t\tend: (1.0, 0.48, 0.08)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tparm: 70
\t\t\tflags: linear, nonlinear
\t\t}
\t\tsize {
\t\t\tstart: 1.5, 2.5
\t\t\tend: 0.4, 0.7
\t\t\tflags: linear
\t\t}
\t\tlength {
\t\t\tstart: 16, 30
\t\t\tend: 5, 10
\t\t\tflags: linear
\t\t}
\t\temissive: 2.9
\t\tmaterials: gfx/exp/df3_spark
\t\tflags: use_physics""",
        # 4. Acrid electrical smoke wisp
        f"""\t\ttype: particle
\t\tname: ElecSmoke
\t\tcount: 4, 6
\t\tlife: 1400, 2200
\t\tdelay: 80, 260
\t\tcull_range: 1400
\t\torigin: (4, {-round(14 * s, 1)}, {-round(14 * s, 1)}), ({round(18 * s, 1)}, {round(14 * s, 1)}, {round(14 * s, 1)})
\t\trotation: 0, 360
\t\trotation_delta: -6, 6
\t\tvelocity: (10, -22, -22), (28, 22, 22)
\t\tgravity: 16, 36
\t\trgb {{
\t\t\tstart: (0.30, 0.30, 0.32)
\t\t\tend: (0.14, 0.14, 0.16)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 0.62, 0.76
\t\t\tend: 0.0
\t\t\tparm: 48, 65
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(12 * s, 1)}, {round(20 * s, 1)}
\t\t\tend: {round(48 * s, 1)}, {round(72 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\tflipbook: (8, 8, 24)
\t\tinner_glow: 0.75, 0.0
\t\tsoft_distance: 24
\t\tmaterials: gfx/exp/df3_smoke
\t\tflags: use_alpha""",
        # 5. Brief blue-white arc light
        f"""\t\ttype: light
\t\tname: ArcLight
\t\tlife: 240
\t\trgb {{
\t\t\tstart: (0.72, 0.86, 1.0)
\t\t\tend: (0.95, 0.55, 0.18)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(320 * s, 1)}
\t\t\tend: 40
\t\t\tflags: linear
\t\t}}""",
        # 6. Metallic Jolt debris
        f"""\t\ttype: debris
\t\tname: DroidDebris
\t\tmin_profile: df3
\t\tcount: 6, 10
\t\tdebris_material: metal
\t\tdebris_radius: {round(48 * s, 1)}
\t\tdebris_intensity: {round(min(1.6, 0.9 * s), 2)}
\t\tdebris_hot_embers: 1""",
    ]


def make_ion_emp_prims(scale: float = 1.0) -> list[str]:
    s = scale
    return [
        # 1. Cold cyan-white plasma flash (zero orange fire)
        f"""\t\ttype: particle
\t\tname: IonFlash
\t\tcount: 1
\t\tlife: 160, 220
\t\torigin: (6, 0, 0)
\t\trotation: 0, 360
\t\trgb {{
\t\t\tstart: (0.82, 0.96, 1.0)
\t\t\tend: (0.18, 0.56, 1.0)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(24 * s, 1)}
\t\t\tend: {round(125 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\temissive: 3.3
\t\tsoft_distance: 24
\t\tmaterials: gfx/exp/df3_flash""",
        # 2. Expanding cyan EMP ring
        f"""\t\ttype: oriented_particle
\t\tname: IonRing
\t\tcount: 1
\t\tlife: 420
\t\torigin: (6, 0, 0)
\t\trotation: 0, 360
\t\trgb {{
\t\t\tstart: (0.72, 0.94, 1.0)
\t\t\tend: (0.12, 0.42, 0.95)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 0.95
\t\t\tend: 0.0
\t\t\tparm: 45
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(14 * s, 1)}
\t\t\tend: {round(190 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\temissive: 3.0
\t\tsoft_distance: 20
\t\tmaterials: gfx/exp/df3_shockwave""",
        # 3. Ionized plasma cloud
        f"""\t\ttype: particle
\t\tname: IonPlasma
\t\tcount: 3, 4
\t\tlife: 520, 760
\t\tdelay: 0, 80
\t\torigin: (4, {-round(16 * s, 1)}, {-round(16 * s, 1)}), ({round(18 * s, 1)}, {round(16 * s, 1)}, {round(16 * s, 1)})
\t\trotation: 0, 360
\t\trotation_delta: -10, 10
\t\trgb {{
\t\t\tstart: (0.55, 0.88, 1.0)
\t\t\tend: (0.10, 0.34, 0.85)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 0.85
\t\t\tend: 0.0
\t\t\tparm: 50
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(18 * s, 1)}, {round(28 * s, 1)}
\t\t\tend: {round(82 * s, 1)}, {round(115 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\tflipbook: (8, 8, 44)
\t\terosion: 0.06, 0.92
\t\tdistortion: 0.03
\t\temissive: 2.6
\t\tsoft_distance: 26
\t\tmaterials: gfx/exp/df3_fireball_add""",
        # 4. Electric cyan sparks
        """\t\ttype: tail
\t\tname: IonSparks
\t\tcount: 14, 18
\t\tlife: 320, 680
\t\tcull_range: 1200
\t\torigin: (0, -10, -10), (10, 10, 10)
\t\tvelocity: (80, -280, -280), (360, 280, 280)
\t\tgravity: -220, -360
\t\trgb {
\t\t\tstart: (0.85, 0.96, 1.0)
\t\t\tend: (0.18, 0.52, 1.0)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}
\t\tsize {
\t\t\tstart: 1.8, 2.8
\t\t\tend: 0.4, 0.8
\t\t\tflags: linear
\t\t}
\t\tlength {
\t\t\tstart: 20, 38
\t\t\tend: 6, 12
\t\t\tflags: linear
\t\t}
\t\temissive: 3.1
\t\tmaterials: gfx/exp/df3_spark""",
        # 5. Cyan dynamic light
        f"""\t\ttype: light
\t\tname: IonLight
\t\tlife: 360
\t\trgb {{
\t\t\tstart: (0.55, 0.86, 1.0)
\t\t\tend: (0.12, 0.35, 0.85)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(460 * s, 1)}
\t\t\tend: 60
\t\t\tflags: linear
\t\t}}""",
        f"""\t\ttype: camera_shake
\t\tname: IonShake
\t\tlife: 450, 650
\t\tbounce: {round(1.6 * s, 1)}, {round(2.8 * s, 1)}
\t\tradius: {round(380 * s, 1)}""",
    ]


def make_heavy_cascade_prims(scale: float = 1.6) -> list[str]:
    s = scale
    return [
        # 1. Primary bright flash
        f"""\t\ttype: particle
\t\tname: CascadeFlash
\t\tcount: 2
\t\tlife: 160, 220
\t\tdelay: 0, 120
\t\torigin: (0, {-round(24 * s, 1)}, {-round(24 * s, 1)}), ({round(24 * s, 1)}, {round(24 * s, 1)}, {round(24 * s, 1)})
\t\trotation: 0, 360
\t\trgb {{
\t\t\tstart: (1.0, 0.94, 0.78)
\t\t\tend: (1.0, 0.52, 0.14)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(28 * s, 1)}
\t\t\tend: {round(125 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\temissive: 3.2
\t\tsoft_distance: 28
\t\tmaterials: gfx/exp/df3_flash""",
        # 2. Ground shockwave ring
        f"""\t\ttype: oriented_particle
\t\tname: CascadeShockwave
\t\tcount: 1
\t\tlife: 460
\t\torigin: (6, 0, 0)
\t\trotation: 0, 360
\t\trgb {{
\t\t\tstart: (1.0, 0.76, 0.42)
\t\t\tend: (0.85, 0.38, 0.12)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 0.85
\t\t\tend: 0.0
\t\t\tparm: 40
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(18 * s, 1)}
\t\t\tend: {round(195 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\temissive: 2.3
\t\tsoft_distance: 24
\t\tmaterials: gfx/exp/df3_shockwave""",
        # 3. Staggered cascading fireballs (0 / 120 / 260 ms secondary pops)
        f"""\t\ttype: particle
\t\tname: CascadeFireballs
\t\tcount: 5, 7
\t\tlife: 820, 1280
\t\tdelay: 0, 280
\t\torigin: ({-round(22 * s, 1)}, {-round(32 * s, 1)}, {-round(24 * s, 1)}), ({round(32 * s, 1)}, {round(32 * s, 1)}, {round(32 * s, 1)})
\t\trotation: 0, 360
\t\trotation_delta: -4, 4
\t\tvelocity: (10, {-round(36 * s, 1)}, {-round(36 * s, 1)}), ({round(48 * s, 1)}, {round(36 * s, 1)}, {round(36 * s, 1)})
\t\tgravity: 16, 40
\t\talpha {{
\t\t\tstart: 0.96
\t\t\tend: 0.0
\t\t\tparm: 55, 72
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(20 * s, 1)}, {round(32 * s, 1)}
\t\t\tend: {round(78 * s, 1)}, {round(115 * s, 1)}
\t\t\tparm: 20, 35
\t\t\tflags: linear, clamp
\t\t}}
\t\tflipbook: (8, 8, 34)
\t\terosion: 0.04, 0.90
\t\tdistortion: 0.03
\t\temissive: 2.6
\t\tblackbody: 1.0
\t\tsoft_distance: 32
\t\tmaterials: gfx/exp/df3_fireball
\t\tflags: use_alpha
\t\tspawn_flags: even_distribution""",
        # 4. Massive towering smoke dome with warm core scatter
        f"""\t\ttype: particle
\t\tname: CascadeSmoke
\t\tcount: 7, 9
\t\tlife: 2200, 3400
\t\tdelay: 140, 480
\t\tcull_range: 2400
\t\torigin: ({-round(20 * s, 1)}, {-round(40 * s, 1)}, {-round(30 * s, 1)}), ({round(40 * s, 1)}, {round(40 * s, 1)}, {round(40 * s, 1)})
\t\trotation: 0, 360
\t\trotation_delta: -4, 4
\t\tvelocity: (16, {-round(44 * s, 1)}, {-round(44 * s, 1)}), ({round(56 * s, 1)}, {round(44 * s, 1)}, {round(44 * s, 1)})
\t\tgravity: 20, 48
\t\trgb {{
\t\t\tstart: (0.26, 0.23, 0.20)
\t\t\tend: (0.12, 0.12, 0.13)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 0.78, 0.90
\t\t\tend: 0.0
\t\t\tparm: 52, 70
\t\t\tflags: linear, nonlinear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(26 * s, 1)}, {round(40 * s, 1)}
\t\t\tend: {round(105 * s, 1)}, {round(155 * s, 1)}
\t\t\tflags: linear
\t\t}}
\t\tflipbook: (8, 8, 18)
\t\tinner_glow: 1.35, 0.0
\t\tsoft_distance: 36
\t\tmaterials: gfx/exp/df3_smoke
\t\tflags: use_alpha""",
        # 5. High-energy flying sparks
        """\t\ttype: tail
\t\tname: CascadeSparks
\t\tcount: 16, 22
\t\tlife: 480, 950
\t\tcull_range: 1800
\t\torigin: (-12, -16, -16), (16, 16, 16)
\t\tvelocity: (110, -320, -320), (420, 320, 320)
\t\tgravity: -420, -640
\t\tbounce: 0.35
\t\trgb {
\t\t\tstart: (1.0, 0.88, 0.52)
\t\t\tend: (1.0, 0.32, 0.05)
\t\t\tflags: linear
\t\t}
\t\talpha {
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tparm: 68
\t\t\tflags: linear, nonlinear
\t\t}
\t\tsize {
\t\t\tstart: 2.0, 3.4
\t\t\tend: 0.5, 1.0
\t\t\tflags: linear
\t\t}
\t\tlength {
\t\t\tstart: 22, 42
\t\t\tend: 6, 12
\t\t\tflags: linear
\t\t}
\t\temissive: 2.8
\t\tmaterials: gfx/exp/df3_spark
\t\tflags: use_physics""",
        # 6. Pulsing blast light
        f"""\t\ttype: light
\t\tname: CascadeLight
\t\tlife: 620
\t\trgb {{
\t\t\tstart: (1.0, 0.72, 0.34)
\t\t\tend: (0.85, 0.26, 0.04)
\t\t\tflags: linear
\t\t}}
\t\talpha {{
\t\t\tstart: 1.0
\t\t\tend: 0.0
\t\t\tflags: linear
\t\t}}
\t\tsize {{
\t\t\tstart: {round(520 * s, 1)}
\t\t\tend: 80
\t\t\tflags: linear
\t\t}}""",
        f"""\t\ttype: camera_shake
\t\tname: CascadeShake
\t\tlife: 650, 950
\t\tbounce: {round(2.0 * s, 1)}, {round(3.4 * s, 1)}
\t\tradius: {round(460 * s, 1)}""",
        f"""\t\ttype: debris
\t\tname: CascadeDebris
\t\tmin_profile: df3
\t\tcount: 9, 14
\t\tdebris_material: metal
\t\tdebris_radius: {round(78 * s, 1)}
\t\tdebris_intensity: 1.5
\t\tdebris_hot_embers: 1""",
    ]


# Map relative effect paths (without leading data/{ja,jo}/effect/) to archetype specs.
TARGETS: dict[str, tuple[str, float]] = {
    # Archetype 1: Fuel / pyro explosions
    "rocket/explosion.dfscript": ("pyro_rocket", 1.15),
    "detpack/explosion.dfscript": ("pyro_detpack", 1.25),
    "tripmine/explosion.dfscript": ("pyro_mine", 1.05),
    "env/small_explode.dfscript": ("pyro_small", 0.72),
    "env/small_explode2.dfscript": ("pyro_small", 0.78),
    "env/med_explode.dfscript": ("pyro_med", 1.05),
    "env/med_explode2.dfscript": ("pyro_med", 1.15),
    "explosions/explosion1.dfscript": ("pyro_med", 1.0),
    "explosions/explosion2.dfscript": ("pyro_med", 1.1),
    "explosion1.dfscript": ("pyro_med", 1.0),
    "explosion2.dfscript": ("pyro_med", 1.1),
    "chunks/metalexplode.dfscript": ("pyro_metal", 0.9),
    # Archetype 2: Thermal detonator
    "thermal/explosion.dfscript": ("thermal", 1.0),
    # Archetype 3: Droids / turrets / consoles
    "explosions/droidexplosion1.dfscript": ("droid", 1.0),
    "explosions/probeexplosion1.dfscript": ("droid", 0.9),
    "explosions/explosion1_console.dfscript": ("droid", 0.8),
    "droidexplosion1.dfscript": ("droid", 1.0),
    "probeexplosion1.dfscript": ("droid", 0.9),
    "mouseexplosion1.dfscript": ("droid", 0.65),
    "emplaced/explode.dfscript": ("droid", 1.1),
    "turret/explode.dfscript": ("droid", 1.0),
    "chunks/sparkexplode.dfscript": ("droid", 0.8),
    "sparks/spark_explosion.dfscript": ("droid", 0.8),
    "spark_explosion.dfscript": ("droid", 0.8),
    # Archetype 4: Ion / EMP
    "env/ion_cannon_explosion.dfscript": ("ion", 1.35),
    # Archetype 5: Heavy / Cascade (ships, AT-ST, huge)
    "explosions/fighter_explosion2.dfscript": ("heavy", 1.55),
    "fighter_explosion2.dfscript": ("heavy", 1.55),
    "explosions/hugeexplosion1.dfscript": ("heavy", 1.75),
    "explosions/hugeexplosion3.dfscript": ("heavy", 1.85),
    "explosions/wedge_explosion1.dfscript": ("heavy", 1.45),
    "env/huge_explosion.dfscript": ("heavy", 1.75),
    "atst/side_alt_explosion.dfscript": ("heavy", 1.35),
    "ships/ship_explosion2.dfscript": ("heavy", 1.65),
    "ships/ls_explosion.dfscript": ("heavy", 1.55),
    "ships/sd_explosion.dfscript": ("heavy", 2.0),
    "ships/swoop_explosion.dfscript": ("heavy", 1.25),
    "ships/tb_explosion.dfscript": ("heavy", 1.65),
    "ships/tf_explosion.dfscript": ("heavy", 1.55),
    "ships/tiebomber_explosion2.dfscript": ("heavy", 1.65),
    "ships/xw_explosion.dfscript": ("heavy", 1.55),
    "ships/z95_explosion.dfscript": ("heavy", 1.55),
}


def build_archetype_prims(kind: str, scale: float) -> list[str]:
    if kind == "thermal":
        return make_thermal_prims()
    if kind == "droid":
        return make_droid_elec_prims(scale)
    if kind == "ion":
        return make_ion_emp_prims(scale)
    if kind == "heavy":
        return make_heavy_cascade_prims(scale)
    if kind == "pyro_metal":
        return make_pyro_prims(scale, "metal", (6, 9))
    if kind in ("pyro_rocket", "pyro_detpack"):
        return make_pyro_prims(scale, "concrete", (7, 11))
    return make_pyro_prims(scale, "rock", (4, 7))


def upgrade_file(path: Path, kind: str, scale: float) -> None:
    old_text = path.read_text(encoding="utf-8", errors="replace")
    repeat_delay, preserved = extract_preserved_blocks(old_text)
    prims = build_archetype_prims(kind, scale) + preserved

    out_lines = [
        "@version 1",
        "@kind data",
        "",
        f"# FX-20: Upgraded DF3 explosion archetype '{kind}' (scale={scale}; profile-adaptable DF1..DF4)",
        "effect {",
        "\tprofile: df3",
    ]
    if repeat_delay is not None:
        out_lines.append(f"\trepeat_delay: {repeat_delay}")
    for idx, body in enumerate(prims):
        out_lines.append(f"\tprim_{idx} {{")
        out_lines.append(body)
        out_lines.append("\t}")
    out_lines.append("}")
    out_lines.append("")

    path.write_text("\n".join(out_lines), encoding="utf-8", newline="\n")
    os.chmod(path, 0o644)


def main() -> int:
    repo_root = Path(__file__).resolve().parents[2]
    updated = 0
    for game in ("ja", "jo"):
        base = repo_root / "data" / game / "effect"
        if not base.is_dir():
            continue
        for rel, (kind, scale) in sorted(TARGETS.items()):
            p = base / rel
            if p.is_file():
                upgrade_file(p, kind, scale)
                updated += 1
    print(f"Upgraded {updated} explosion .dfscript file(s) across JA and JO.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
