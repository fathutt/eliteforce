#!/usr/bin/env python3
"""Which materials in a shader set are hand-built stand-ins for light in air.

The engine has this classifier too - R_IsFakeLightVolume in tr_shader.cpp - and
that is the one that matters at runtime. This is the same six questions asked of
.shader text instead of parsed shaders, and it exists so that the number written
into that comment can be reproduced by anybody holding the assets rather than
taken on trust.

It is also how the number was arrived at in the first place. The first attempt
was "additive and nonsolid", which catches 165 materials in retail Academy and
is mostly glass, water and force fields; the second added the clamp and the
liquid exclusion and catches 13, every one of them a light beam. A classifier is
worth exactly what its false positives cost, and the only way to know that
number is to run it over a real asset set and read the list.

What it looks for, and why each one - the long form is in tr_shader.cpp:

  additive          it only ADDS light: it cannot darken and cannot occlude
  no lightmap       it is not lit BY the world; it is the light
  clamped image     the gradient runs once, from the source to nothing. A
                    tiling gradient would draw a second lamp in mid-air, so a
                    beam is clamped and a glowing wall strip is not
  nonsolid         \\
  nomarks           |  nothing collides with it, marks it or explodes against
  noimpact         /   it: not an object, an appearance
  not autosprite    a flare faces the camera; a shaft is part of the room
  not a liquid      the material already said what it is, in words

Measured over the shipped sets on 21 August 2026:

    Jedi Academy    3391 materials ->  13
    Jedi Outcast    1191 materials ->   0

The zero is about VOLUMES and not about the game. Outcast has plenty of light
shafts; it paints them into the wall texture as a lightmapped surface with an
additive glow layer (textures/nar_hideout/lightshaft, textures/bespin/
u_shaftwall), and it has effects/env/light_cone.efx, a cylinder primitive that
comes from the FX scheduler. Neither is additive unlit geometry and neither is
this tool's to find. See the note in tr_shader.cpp.

Usage:
    tools/audit/light_volumes.py <directory of .shader files> [--verbose]
"""

from __future__ import annotations

import glob
import os
import re
import sys

BLOCK = re.compile(r"([^\s{}]+)\s*\{", re.S)
COMMENT = re.compile(r"//[^\n]*")


def materials(path: str):
    """-> (name, body) for every top-level block in one .shader file."""
    text = COMMENT.sub("", open(path, errors="replace").read())
    out, i = [], 0
    while True:
        m = BLOCK.search(text, i)
        if not m:
            return out
        depth, j = 1, m.end()
        while j < len(text) and depth:
            if text[j] == "{":
                depth += 1
            elif text[j] == "}":
                depth -= 1
            j += 1
        out.append((m.group(1), text[m.end():j - 1]))
        i = j


def is_light_volume(body: str) -> bool:
    low = re.sub(r"[ \t]+", " ", body.lower())

    if any("surfaceparm " + p in low for p in ("water", "slime", "lava")):
        return False
    if not all("surfaceparm " + p in low for p in ("nonsolid", "nomarks", "noimpact")):
        return False
    if "q3map_nolightmap" not in low and "surfaceparm nolightmap" not in low:
        return False
    if "map $lightmap" in low:
        return False
    if "deformvertexes autosprite" in low:
        return False

    additive = "blendfunc gl_one gl_one" in low or re.search(r"blendfunc add\b", low)
    return bool(additive and "clampmap " in low)


def main(argv: list[str]) -> int:
    args = [a for a in argv[1:] if not a.startswith("--")]
    verbose = "--verbose" in argv

    if len(args) != 1 or not os.path.isdir(args[0]):
        print(__doc__.rstrip().rsplit("Usage:", 1)[-1].strip(), file=sys.stderr)
        return 2

    files = sorted(glob.glob(os.path.join(args[0], "*.shader")))
    if not files:
        print("no .shader files in %s" % args[0], file=sys.stderr)
        return 2

    total, hits = 0, []
    for path in files:
        for name, body in materials(path):
            total += 1
            if is_light_volume(body):
                hits.append((name, os.path.basename(path)))

    for name, where in sorted(hits):
        print("%-52s %s" % (name, where))

    print("%d material(s) in %d file(s), %d light volume(s)"
          % (total, len(files), len(hits)))

    if verbose and not hits:
        print("none - which is the answer for Jedi Outcast, and which means no "
              "additive unlit VOLUMES rather than no light shafts: its are "
              "painted into the wall texture or come from the effect system")

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
