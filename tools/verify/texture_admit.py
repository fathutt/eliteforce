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
  3. HOW BIG IS THE SURFACE VARIATION. A styled texture fails by having too
     many small marks: they read as a pattern, and a pattern reads as tiling.
     This one is calibrated against the STYLE REFERENCE, not against retail,
     because retail is what the styling is leaving behind.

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
    # Characteristic wavelength of the surface texture. Subtract the picture's
    # own broad structure, clip the drawn lines away, and ask where the rest of
    # the energy sits. Big number: variation at the scale of whole panels.
    # Small number: a field of little marks.
    #
    # ALWAYS MEASURED ON A 512 SQUARE, never at native size. The blur that
    # removes the broad structure has a fixed radius, so measuring a 1024 image
    # and scaling the answer afterwards is a DIFFERENT measurement, not the same
    # one in other units - it gave 34 where the calibration gave 66 on the same
    # file. Crop to a centred square, resample to 512, then measure.
    from PIL import ImageFilter
    src = Image.open(path).convert("L")
    iw, ih = src.size
    side = min(iw, ih)
    src = src.crop(((iw - side) // 2, (ih - side) // 2,
                    (iw - side) // 2 + side, (ih - side) // 2 + side))
    N = 512
    src = src.resize((N, N), Image.LANCZOS)
    g = np.asarray(src).astype(np.float64)
    broad = np.asarray(src.filter(ImageFilter.GaussianBlur(24))).astype(np.float64)
    res = g - broad
    clip = np.quantile(np.abs(res), 0.97)
    res = np.clip(res, -clip, clip)
    win = np.hanning(N)
    res = (res - res.mean()) * win[:, None] * win[None, :]
    P = np.fft.fftshift(np.abs(np.fft.fft2(res)) ** 2)
    yy, xx = np.mgrid[0:N, 0:N]
    rad = np.hypot(yy - N / 2, xx - N / 2)
    ks = np.arange(2, N // 2)
    prof = np.array([P[(rad >= i - 0.5) & (rad < i + 0.5)].mean() for i in ks])
    prof = prof / prof.sum()
    lam = float((prof * (N / ks)).sum())

    step = float(np.abs(a[:, 1:, :] - a[:, :-1, :]).mean())
    sh = float(np.abs(a[:, 0, :] - a[:, -1, :]).mean()) / max(step, 1e-6)
    sv = float(np.abs(a[0, :, :] - a[-1, :, :]).mean()) / max(step, 1e-6)
    return dict(size=(w, h), light_share=light_share, corner_ratio=ratio,
                seam_h=sh, seam_v=sv, lam=lam)


# MEASURED AGAINST RETAIL, NOT GUESSED. Six retail textures give light 0.05-0.27
# and a corner ratio 1.11-2.00; the two styled examples of 13.09 give 0.24/0.43
# and 3.78/5.15. The thresholds sit above every retail value and below both
# styled ones, with margin, because a check that refuses the original data is a
# broken ruler, not a strict one.
LIGHT_SHARE_MAX = 0.32
CORNER_RATIO_MAX = 2.20

# THE WAVELENGTH IS CALIBRATED AGAINST THE STYLE REFERENCE, NOT AGAINST RETAIL.
# Nine McQuarrie scans supplied by the owner give 69.6 to 123.2, median 95.8,
# in pixels of a 512-normalised square crop. The two styled doors that were
# refused by eye give 52.4 and 65.7 - BELOW the reference band, which is the
# measurable form of "the strokes are too visible": too many marks, too small,
# so they read as a pattern and a pattern reads as tiling.
#
# CAVEAT, AND IT IS NOT A SMALL ONE: five of the nine reference scans carry
# almost no energy above 0.6 Nyquist at their native size (0.002 to 0.003),
# which means they were upscaled before we ever saw them. The wavelength is a
# mid-scale measure and survives that better than any fine-grain measure would,
# but the band below is a first calibration on nine files, not a law.
#
# THIS LIMIT IS FOR STYLED OUTPUT AND FOR NOTHING ELSE. Two of the six retail
# textures fall below it (bigwall02 at 50, block2 at 36) and that is correct:
# retail is noisy, and the noise is exactly what the styling removes. Running
# this check on retail and reading the result as a verdict would be the same
# mistake as the blanket seam check.
#
# AND DO NOT RUN THE WHOLE CHECK ON A PAINTING. The reference scans fail the
# light and corner rules nine times out of nine, at light 0.18 to 0.79 and
# corners up to 18.9x, because they are SCENES: a painting of a hangar has a
# light source in it and is supposed to. The light rules are calibrated on
# retail texture maps and judge texture maps; the wavelength is calibrated on
# the paintings and judges style. Two rulers, two sources, one tool.
#
# WHAT MADE THIS RULER BELIEVABLE: it was checked against three styled images
# whose verdict was already known from the owner's eye, and it agreed with all
# three in the right order. The image he described as having soft, almost
# invisible strokes measures 87 - inside the reference band. The two he refused
# as too visibly brushed measure 52 and 66 - below it.
#
# THE BAND IS BIASED UPWARD AND THE BIAS IS KNOWN. In a painting the mid-scale
# variation includes the painted FORMS - a hull, a cast shadow, a figure. In a
# texture map the forms are drawn lines, and this measure clips those away, so
# what is left is mostly the surface itself. The two numbers are therefore not
# quite the same quantity, and the reference band sits higher than a texture
# needs to reach. Treat 70 as a floor that catches a field of small marks, not
# as a target to chase toward 95.
#
# WHAT REPLACES IT: as accepted textures accumulate, the band should be
# re-anchored on THEM rather than on the paintings. The first accepted one, on
# 13.09, measures 70.2 - which is the floor, exactly, and which is also how the
# owner described it: closer to right, not right.
#
# AND IT APPLIES TO MANUFACTURED SURFACES ONLY. A door, a bulkhead, a console:
# things that were machined, and whose surface is therefore meant to be calm.
# Rock, sand, snow, foliage, rust and dirt carry small-scale structure because
# the material does, and refusing them for it would be the blanket seam check
# all over again. This is not a corner case: of the 3370 textures under
# base/textures, the plainly natural groups alone - yavin, desert, hoth,
# rocky_ruins, rift, korriban, skies - come to 796, and that is before decals
# and effects. Pass --organic for those and the wavelength is printed, not
# judged.
LAMBDA_MIN = 70.0

# THE SEAM IS NOT PART OF THE VERDICT, AND THAT IS A MEASUREMENT, NOT A MERCY.
# The same six retail textures fail a blanket seam check five times out of six:
# cellwall 15.8x horizontally and 1.8x vertically, block2 1.4x and 7.1x. Retail
# textures tile on the axis their brushes repeat them on and on no other, and
# the engine, not the file, knows which. So the seam is printed and never
# refused; the axis is decided per texture when the shader is written.


def main(argv):
    organic = "--organic" in argv
    paths = [p for p in argv[1:] if not p.startswith("-")]
    bad = 0
    for p in paths:
        m = measure(p)
        fails = []
        if m["light_share"] > LIGHT_SHARE_MAX:
            fails.append("light %.2f > %.2f" % (m["light_share"], LIGHT_SHARE_MAX))
        if m["corner_ratio"] > CORNER_RATIO_MAX:
            fails.append("corners %.2fx > %.2fx" % (m["corner_ratio"], CORNER_RATIO_MAX))
        if m["lam"] < LAMBDA_MIN and not organic:
            fails.append("marks too small, lambda %.0f < %.0f" % (m["lam"], LAMBDA_MIN))
        verdict = "FAIL  " + "; ".join(fails) if fails else "ok"
        if organic and m["lam"] < LAMBDA_MIN:
            verdict += "   (lambda %.0f not judged: --organic)" % m["lam"]
        print("%-46s %4dx%-4d light %.2f  corners %.2fx  lambda %5.1f  seam %.1f/%.1f  %s"
              % (p.split("/")[-1][:46], m["size"][0], m["size"][1], m["light_share"],
                 m["corner_ratio"], m["lam"], m["seam_h"], m["seam_v"], verdict))
        if fails:
            bad += 1
    print("%d of %d refused" % (bad, len(paths)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
