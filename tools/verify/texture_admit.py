#!/usr/bin/env python3
"""Admission check for a styled texture: baked light and wrap seam.

Two questions, both answerable without an engine and without a human:

  1. IS THE LIGHT IN THE ALBEDO. A texture map carries material, not lighting;
     the renderer supplies the light. A smooth brightness field across the map
     means the generator drew a light source, and that light will add to the
     scene's light instead of replacing it.
  2. DOES IT WRAP. A wall texture repeats. If the left column and the right
     column do not meet, the repeat shows as a grid, and no amount of style
     saves it.

The ruler for both is the picture's OWN average neighbouring-pixel step, so a
noisy texture is not punished for being noisy and a smooth one is not let off.
"""
import sys
import numpy as np
from PIL import Image


def srgb_to_linear(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def measure(path):
    a = np.asarray(Image.open(path).convert("RGB")).astype(np.float64)
    lin = srgb_to_linear(a / 255.0)
    L = 0.2126 * lin[..., 0] + 0.7152 * lin[..., 1] + 0.0722 * lin[..., 2]
    h, w = L.shape
    y, x = np.mgrid[0:h, 0:w]
    xn = (x / (w - 1)) * 2 - 1
    yn = (y / (h - 1)) * 2 - 1
    A = np.stack([np.ones_like(xn), xn, yn, xn * xn, yn * yn, xn * yn], -1).reshape(-1, 6)
    coef, *_ = np.linalg.lstsq(A, L.reshape(-1), rcond=None)
    fit = (A @ coef).reshape(h, w)
    span = float(fit.max() - fit.min())
    total = float(L.max() - L.min())
    light_share = span / total if total > 0 else 0.0
    b = max(8, min(h, w) // 8)
    corners = [L[:b, :b].mean(), L[:b, -b:].mean(), L[-b:, :b].mean(), L[-b:, -b:].mean()]
    ratio = max(corners) / max(min(corners), 1e-6)
    step = float(np.abs(a[:, 1:, :] - a[:, :-1, :]).mean())
    sh = float(np.abs(a[:, 0, :] - a[:, -1, :]).mean()) / max(step, 1e-6)
    sv = float(np.abs(a[0, :, :] - a[-1, :, :]).mean()) / max(step, 1e-6)
    return dict(size=(w, h), light_share=light_share, corner_ratio=ratio,
                seam_h=sh, seam_v=sv)


# MEASURED AGAINST RETAIL, NOT GUESSED. Six retail textures give light 0.05-0.27
# and a corner ratio 1.11-2.00; the two styled examples of 13.09 give 0.24/0.43
# and 3.78/5.15. The thresholds sit above every retail value and below both
# styled ones, with margin, because a check that refuses the original data is a
# broken ruler, not a strict one.
LIGHT_SHARE_MAX = 0.32
CORNER_RATIO_MAX = 2.20

# THE SEAM IS NOT PART OF THE VERDICT, AND THAT IS A MEASUREMENT, NOT A MERCY.
# The same six retail textures fail a blanket seam check five times out of six:
# cellwall 15.8x horizontally and 1.8x vertically, block2 1.4x and 7.1x. Retail
# textures tile on the axis their brushes repeat them on and on no other, and
# the engine, not the file, knows which. So the seam is printed and never
# refused; the axis is decided per texture when the shader is written.


def main(argv):
    paths = [p for p in argv[1:] if not p.startswith("-")]
    bad = 0
    for p in paths:
        m = measure(p)
        fails = []
        if m["light_share"] > LIGHT_SHARE_MAX:
            fails.append("light %.2f > %.2f" % (m["light_share"], LIGHT_SHARE_MAX))
        if m["corner_ratio"] > CORNER_RATIO_MAX:
            fails.append("corners %.2fx > %.2fx" % (m["corner_ratio"], CORNER_RATIO_MAX))
        verdict = "FAIL  " + "; ".join(fails) if fails else "ok"
        print("%-52s %4dx%-4d light %.2f  corners %.2fx  seam %.1f/%.1f  %s"
              % (p.split("/")[-1], m["size"][0], m["size"][1], m["light_share"],
                 m["corner_ratio"], m["seam_h"], m["seam_v"], verdict))
        if fails:
            bad += 1
    print("%d of %d refused" % (bad, len(paths)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
