#!/usr/bin/env python3
"""A tiling water normal map, from the ocean spectrum rather than from taste.

WHY THIS FILE EXISTS. The liquid shader used to build its normal from four sine
waves summed in closed form. That was chosen so the caustic could take the second
derivative analytically, and it decided the look of the water for the sake of an
effect nobody was looking at. A sum of sines has STRAIGHT, EVENLY SPACED,
PARALLEL wavefronts - so the river on yavin1 came out as a flight of stairs
running across it, at every distance, and no amount of adjusting the four
amplitudes was going to change that. Measured on the user's own screenshot: the
bands were 2 pixels apart at the far end and 24 at the near one, growing smoothly
with perspective, which is a world-space periodic pattern and nothing else.

WHAT THIS DOES INSTEAD is Jerry Tessendorf's method, from the SIGGRAPH course
notes "Simulating Ocean Water" (the 2004 revision). It is the reference work for
water in real time and every game that looks right is standing on it:

  1. A wave height spectrum, Phillips, which says how much energy the sea has at
     each wavelength and each direction for a given wind.
  2. A field of complex amplitudes drawn at random from that spectrum, with the
     conjugate symmetry that makes the result real.
  3. An inverse Fourier transform, which turns those amplitudes into a height
     field.

The result is NOISE-LIKE. It has no straight fronts and no repetition the eye can
find, because it is not a sum of a handful of waves - it is a sum of every wave
the grid can hold, with random phases. And because the transform is periodic, the
tile wraps exactly: that is free, and it is why an FFT is the right tool rather
than an inconvenience.

WHAT IS BAKED AND WHAT IS NOT. This writes ONE static tile per band. The waves do
not evolve inside it; motion at runtime comes from scrolling two or three bands
of different physical size past each other, which is what every shipped water
shader does and what makes the surface read as alive rather than as sliding
wallpaper. Tessendorf's time term is in the maths here and deliberately not used
yet - an evolving field means a sequence of slices, a new image type in the
renderer, and sixty times the texture memory, and it is the second improvement
rather than the first.

A texture also brings the thing the closed form could never have: A MIP CHAIN.
The old field aliased into a moire at distance because nothing averaged away what
no longer fit between two pixels, and the fix for that was written by hand. The
sampler does it correctly and for nothing.

Caustics are dropped. They were the reason for the closed form and they are worth
less than the water.
"""

import argparse
import math
import os
import sys

import numpy as np

# Gravity, in metres per second squared. The spectrum is physics, so it is done
# in physical units and converted at the end; a patch measured in game units with
# gravity of 9.81 would be a sea with waves the size of a fingernail.
GRAVITY = 9.81

# Game units in a metre. A Quake unit is about an inch, and the player is 56 of
# them tall - call it forty to the metre, which puts a person at 1.4m. Exposed as
# an option because it is a guess about the game's scale and not a constant of
# nature.
UNITS_PER_METRE = 40.0


def phillips(kx, ky, wind_speed, wind_dir, smallest):
    """The Phillips spectrum: how much energy the sea has at each wave vector.

    Three factors, and each one is doing a job:

      exp( -1 / (k L)^2 ) / k^4    the shape of a wind sea. L = V^2/g is the
                                   largest wave the wind can raise, and below it
                                   the energy falls away as the fourth power of
                                   the wave number - which is what makes big
                                   waves carry the shape and small ones the
                                   detail, in the right proportion, without
                                   anybody choosing four amplitudes by hand.

      |k.w|^2                      directionality. Waves travel with the wind,
                                   and this is what stops the field being
                                   isotropic mush. Squared rather than to a
                                   higher power because a river is not an ocean
                                   under a gale.

      exp( -k^2 l^2 )              a cut at the small end. Without it the
                                   spectrum keeps handing out energy at
                                   wavelengths finer than the grid can hold, and
                                   what that becomes is not detail but noise.
    """
    k2 = kx * kx + ky * ky

    # The zero wave vector is the mean height, which is not a wave. Left at zero
    # rather than divided by, and the mask is what keeps the division below from
    # producing an infinity that later becomes a NaN across the whole tile.
    ok = k2 > 1e-12

    k2 = np.where(ok, k2, 1.0)
    k = np.sqrt(k2)

    largest = wind_speed * wind_speed / GRAVITY

    dirx, diry = math.cos(wind_dir), math.sin(wind_dir)
    cosine = (kx * dirx + ky * diry) / k

    spectrum = np.exp(-1.0 / (k2 * largest * largest)) / (k2 * k2)
    spectrum *= cosine * cosine
    spectrum *= np.exp(-k2 * smallest * smallest)

    return np.where(ok, spectrum, 0.0)


def amplitudes(size, patch, wind_speed, wind_dir, smallest, rng):
    """The complex amplitude of every wave the grid can hold.

    HERMITIAN BY CONSTRUCTION, which is the one thing in this file that is easy
    to get wrong and silent about it. A real height field has an amplitude
    spectrum where h(-k) is the conjugate of h(k); build it without that and the
    inverse transform comes out complex, everybody takes the real part, and what
    they get is a field with half the energy in it and the wrong statistics.
    Nothing complains. The selftest asserts the imaginary part is nought.

    Done by building half the plane and reflecting it, rather than by drawing the
    whole plane and hoping - a draw that is symmetric on average is not symmetric.
    """
    # Wave vectors. n and m run over the signed frequencies the way numpy's own
    # fftfreq orders them, so no shifting is needed before the transform.
    n = np.fft.fftfreq(size, d=1.0 / size)
    kx = (2.0 * math.pi * n / patch)[:, None] * np.ones((1, size))
    ky = (2.0 * math.pi * n / patch)[None, :] * np.ones((size, 1))

    energy = phillips(kx, ky, wind_speed, wind_dir, smallest)

    # Two independent gaussians per wave: Tessendorf's h0. The half comes from
    # wanting unit variance out of the pair.
    real = rng.normal(size=(size, size))
    imag = rng.normal(size=(size, size))
    h0 = (real + 1j * imag) * np.sqrt(energy * 0.5)

    # The reflection. h0[-n, -m] with the sign of the index taken modulo the
    # grid, which is what numpy's negative indexing already means.
    mirrored = np.conj(h0[(-np.arange(size)) % size][:, (-np.arange(size)) % size])

    # Averaging the field with its own mirror leaves a field that IS its own
    # mirror. The energy lost by averaging two independent draws is put back by
    # the root of two.
    h0 = (h0 + mirrored) * (0.5 * math.sqrt(2.0))

    return h0, kx, ky


def height_and_slope(h0, kx, ky, time=0.0):
    """The height field and its two slopes, from the amplitudes.

    The slopes are taken IN THE TRANSFORM, not by differencing the height
    afterwards: multiplying an amplitude by i*k is exactly differentiating, so
    the slope field is as exact as the height field and costs one more transform.
    Differencing a baked height map would throw away the accuracy the spectrum
    was computed to.
    """
    if time != 0.0:
        # Deep water dispersion: a wave's speed depends on its length, which is
        # what makes a real sea change shape rather than slide. Present, correct,
        # and not used yet - see the note at the top about why the tile is
        # static.
        k = np.sqrt(kx * kx + ky * ky)
        omega = np.sqrt(GRAVITY * k)
        mirrored = np.conj(h0[(-np.arange(h0.shape[0])) % h0.shape[0]]
                           [:, (-np.arange(h0.shape[1])) % h0.shape[1]])
        h = h0 * np.exp(1j * omega * time) + mirrored * np.exp(-1j * omega * time)
    else:
        h = h0

    size = h.shape[0]
    scale = size * size

    height = np.fft.ifft2(h) * scale
    slope_x = np.fft.ifft2(1j * kx * h) * scale
    slope_y = np.fft.ifft2(1j * ky * h) * scale

    return height, slope_x, slope_y


def normal_map(slope_x, slope_y, steepness):
    """Slopes as an OpenGL-convention tangent-space normal, 0..1 per channel.

    The normal of a height field is ( -dh/dx, -dh/dy, 1 ), normalised. steepness
    is what the slopes are multiplied by first, and it is the only aesthetic
    number in this file: the spectrum says what SHAPE the surface has, and this
    says how strongly it is felt. Set from the field's own RMS slope so that the
    number means the same thing whatever patch size or wind it was built with.
    """
    sx = np.real(slope_x)
    sy = np.real(slope_y)

    rms = math.sqrt(float(np.mean(sx * sx + sy * sy)) * 0.5)

    if rms > 1e-9:
        sx = sx * (steepness / rms)
        sy = sy * (steepness / rms)

    nx = -sx
    ny = -sy
    nz = np.ones_like(nx)

    length = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny, nz = nx / length, ny / length, nz / length

    out = np.stack((nx, ny, nz), axis=-1)

    return out * 0.5 + 0.5


# How many of the wind's largest waves have to fit across a tile before it stops
# looking like a tile.
#
# MEASURED, on this generator, by autocorrelation - the same measurement the
# selftest makes:
#
#     waves per tile     1     2     5    14    20    31   126
#     self-correlation  .54   .48   .45   .36   .28   .22   .05
#
# A tile whose longest wave is as long as the tile itself is one swell, and it
# repeats visibly however good the spectrum behind it is. Twelve is where the
# curve has flattened enough to be worth the texture; below it the tool refuses,
# because a tile that repeats is exactly the defect this whole file exists to
# remove and it would be silent.
MIN_WAVES_PER_TILE = 12.0

# And the other end: the wind's largest wave has to be MANY texels across.
#
# Not because of the grid limit - four texels would satisfy that - but because a
# band needs a RANGE of wavelengths to look like anything. Phillips puts its
# energy between the wind's longest wave and the small-wave cut below, and the
# cut is three texels; a band whose longest wave is five texels therefore has a
# spectrum five texels wide, which is one wavelength, which is a sine. Sixteen
# leaves the better part of a decade between the two ends, and that is what the
# eye reads as a surface.
MIN_TEXELS_PER_WAVE = 16.0


def largest_wave(wind_speed, units_per_metre=UNITS_PER_METRE):
    """The longest wave this wind raises, in game units. Tessendorf's L = V^2/g."""
    return wind_speed * wind_speed / GRAVITY * units_per_metre


def check_band(size, patch_units, wind_speed, units_per_metre=UNITS_PER_METRE):
    """What is wrong with this band, or None. See the two constants above."""
    biggest = largest_wave(wind_speed, units_per_metre)

    if biggest <= 0.0:
        return "a wind speed of nought raises no waves at all"

    per_tile = patch_units / biggest

    if per_tile < MIN_WAVES_PER_TILE:
        return ("only %.1f of the wind's largest waves fit across this tile, and "
                "it takes %g. A %g m/s wind raises waves %.0f units long; either "
                "widen the patch past %.0f units or drop the wind."
                % (per_tile, MIN_WAVES_PER_TILE, wind_speed, biggest,
                   biggest * MIN_WAVES_PER_TILE))

    texels = biggest / (patch_units / size)

    if texels < MIN_TEXELS_PER_WAVE:
        return ("the wind's largest wave is %.1f texels across and it takes %g. "
                "This band's own dominant feature is at the grid limit, so what "
                "comes out is noise rather than waves: raise the wind, narrow "
                "the patch, or use more texels."
                % (texels, MIN_TEXELS_PER_WAVE))

    return None


# Where the spectrum is cut at the small end, in TEXELS rather than in metres.
#
# Phillips keeps handing out energy at every wavelength the grid can hold, right
# up to two texels - and two texels is the finest thing a grid can represent at
# all, so what arrives there is not detail, it is the same aliasing this whole
# change is about, baked in. Cutting at a few texels leaves a field that looks
# like water rather than like felt.
#
# Set from the texel and not from a fixed physical size on purpose: the three
# bands are three different physical scales, and a cut in metres would be far
# below the grid on the coarse one and eat the fine one alive.
SMALLEST_TEXELS = 3.0


def build(size, patch_units, wind_speed, wind_dir, steepness, seed,
          units_per_metre=UNITS_PER_METRE, smallest=None, checked=True):
    """One tile, as height-by-width-by-three floats in 0..1."""
    if checked:
        wrong = check_band(size, patch_units, wind_speed, units_per_metre)

        if wrong:
            raise SystemExit("this band would repeat: " + wrong)

    patch = patch_units / units_per_metre

    if smallest is None:
        smallest = SMALLEST_TEXELS * patch / size

    rng = np.random.default_rng(seed)

    h0, kx, ky = amplitudes(size, patch, wind_speed, math.radians(wind_dir),
                            smallest, rng)
    height, slope_x, slope_y = height_and_slope(h0, kx, ky)

    return normal_map(slope_x, slope_y, steepness), height


def write_png(path, image):
    from PIL import Image

    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    data = (np.clip(image, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    Image.fromarray(data, "RGB").save(path)


# --- selftest --------------------------------------------------------------

def selftest():
    failures = []

    def check(condition, what):
        print(("ok   " if condition else "FAIL ") + what)
        if not condition:
            failures.append(what)

    size = 512
    normal, height = build(size, patch_units=1024.0, wind_speed=3.96, wind_dir=30.0,
                           steepness=0.35, seed=1)

    # THE FIELD IS REAL. This is the check that earns its place: get the
    # conjugate symmetry wrong and the inverse transform comes out complex,
    # taking the real part still produces a plausible-looking picture, and the
    # statistics are quietly wrong. Nothing else here would notice.
    worst = float(np.max(np.abs(np.imag(height))))
    scale = float(np.max(np.abs(np.real(height)))) + 1e-30
    check(worst / scale < 1e-9,
          "the height field is real: imaginary part is %.2e of the real one"
          % (worst / scale))

    # IT TILES. The transform is periodic, so the last column and the first are
    # neighbours - and the step across that seam has to be no worse than a step
    # anywhere else. A field that did not wrap would show a hard line down the
    # middle of every water surface in the game.
    seam = np.mean(np.abs(normal[:, -1] - normal[:, 0]))
    inside = np.mean(np.abs(normal[:, 1:] - normal[:, :-1]))
    check(seam < inside * 1.5,
          "the tile wraps: the seam step is %.4f against %.4f inside"
          % (seam, inside))

    seam = np.mean(np.abs(normal[-1, :] - normal[0, :]))
    inside = np.mean(np.abs(normal[1:, :] - normal[:-1, :]))
    check(seam < inside * 1.5, "and it wraps the other way too")

    # THE NORMALS ARE UNIT LENGTH once decoded, or the shader lights with a
    # vector that is not a direction.
    decoded = normal * 2.0 - 1.0
    lengths = np.sqrt(np.sum(decoded * decoded, axis=-1))
    check(abs(float(np.max(lengths)) - 1.0) < 1e-6
          and abs(float(np.min(lengths)) - 1.0) < 1e-6,
          "every normal is unit length")

    # AND THEY POINT UP. A normal map whose blue channel dips below a half has a
    # surface facing into itself somewhere.
    check(float(np.min(decoded[:, :, 2])) > 0.0, "no normal points downwards")

    # IT DOES NOT REPEAT, WHICH IS THE WHOLE REASON FOR THIS FILE.
    #
    # Measured by autocorrelation, and the test carries the thing it rejects: the
    # old shader's field, four sines, is built here and put through the same
    # measurement. A sum of a few sines correlates with itself again and again as
    # you slide it - that is what a repeating pattern IS, and on screen it is the
    # flight of stairs across the river. A field drawn from a spectrum with
    # random phases correlates with itself at the origin and nowhere else.
    #
    # Slope rather than height, because slope is what the normal map carries and
    # what the eye sees. Phillips puts most of its ENERGY in the longest waves,
    # by the fourth power, so a spread measured on height says little about what
    # the surface looks like.
    def repeats(field, dominant):
        """The strongest correlation the field has with a shifted copy of itself.

        EXCLUDING A DISC OF ONE AND A HALF DOMINANT WAVELENGTHS, and that radius
        has to scale or the measure is not a measure. Any field is correlated
        with itself over its own longest feature - that is what "smooth" means -
        so a fixed radius reads a smooth field as a repeating one and makes the
        answer depend on the band rather than on the defect.
        """
        f = field - field.mean()
        power = np.abs(np.fft.fft2(f)) ** 2
        corr = np.real(np.fft.ifft2(power))
        corr = corr / corr.flat[0]

        n = corr.shape[0]
        idx = np.minimum(np.arange(n), n - np.arange(n))
        radius = dominant * 1.5
        far = (idx[:, None] ** 2 + idx[None, :] ** 2) > radius * radius

        return float(np.max(np.abs(corr[far])))

    grid, patch, wind = 512, 2048.0, 5.6
    field, _ = build(grid, patch, wind, 30.0, 0.35, 7)
    dominant = largest_wave(wind) / (patch / grid)
    ours = repeats(field[:, :, 0] - 0.5, dominant)

    # The field this replaces: four sines at unrelated angles, the wavelengths
    # and slopes the shader shipped with, measured by the same rule against its
    # own longest wave.
    x, y = np.meshgrid(np.arange(grid), np.arange(grid))
    sines = np.zeros((grid, grid))
    longest = 96.0

    for (dx, dy), length, amp in ((( 1.00,  0.17), 1.00, 1.00),
                                  ((-0.31,  1.00), 0.53, 1.04),
                                  (( 0.67, -0.74), 0.27, 1.04),
                                  ((-0.88, -0.43), 0.13, 1.00)):
        norm = math.hypot(dx, dy)
        k = 2.0 * math.pi / (length * longest)
        sines += amp * np.sin((x * dx / norm + y * dy / norm) * k)

    theirs = repeats(sines, longest)

    check(ours < 0.35,
          "the field does not repeat: strongest self-correlation %.3f" % ours)
    check(theirs > 0.6,
          "and the four sines it replaces do: %.3f" % theirs)
    check(ours < theirs * 0.5,
          "which is less than half as much (%.3f against %.3f)" % (ours, theirs))

    # DETERMINISTIC, or the checked-in tiles cannot be compared against the
    # generator that made them.
    again, _ = build(size, patch_units=1024.0, wind_speed=3.96, wind_dir=30.0,
                     steepness=0.35, seed=1)
    check(np.array_equal(normal, again), "the same seed gives the same tile")

    other, _ = build(size, patch_units=1024.0, wind_speed=3.96, wind_dir=30.0,
                     steepness=0.35, seed=2)
    check(not np.array_equal(normal, other), "a different seed does not")

    # THE WIND HAS A DIRECTION. Waves travel with it, so a field built with a
    # wind along x has more slope along x than across it. Without the |k.w|^2
    # factor the field is isotropic and this fails.
    along, _ = build(512, 1024.0, 3.96, 0.0, 0.35, 3)
    decoded = along * 2.0 - 1.0
    across_x = float(np.mean(np.abs(decoded[:, :, 0])))
    across_y = float(np.mean(np.abs(decoded[:, :, 1])))
    check(across_x > across_y * 1.3,
          "the field follows the wind: %.4f along against %.4f across"
          % (across_x, across_y))

    # STEEPNESS MEANS THE SAME THING at any patch size, because it is set from
    # the field's own RMS slope rather than from the spectrum's amplitude.
    small, _ = build(512, 512.0, 2.8, 30.0, 0.35, 4)
    big, _ = build(512, 2048.0, 5.6, 30.0, 0.35, 4)

    def tilt(image):
        d = image * 2.0 - 1.0
        return float(np.mean(np.sqrt(d[:, :, 0] ** 2 + d[:, :, 1] ** 2)))

    check(abs(tilt(small) - tilt(big)) < 0.05 * tilt(big),
          "a tile of 128 units and one of 1024 come out equally steep")

    # THE GUARD FIRES. A band whose longest wave is as long as its tile is the
    # commonest way to bake something that repeats, and it looks perfectly
    # reasonable in the manifest.
    check(check_band(256, 512.0, 8.0) is not None,
          "a tile narrower than its own swell is refused")
    check(check_band(512, 2048.0, 1.0) is not None,
          "and so is a band with no room between its longest wave and the grid")
    check(check_band(512, 2048.0, 5.6) is None,
          "a band with room for both is accepted")

    if failures:
        print("%d selftest failure(s)" % len(failures), file=sys.stderr)
        return 1

    print("oceanfft: selftest passed")
    return 0


def main(argv):
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--size", type=int, default=256,
                   help="the tile, in texels. A power of two; the transform is "
                        "over exactly this grid, so it is also how many waves "
                        "the field can hold")
    p.add_argument("--patch", type=float, default=512.0,
                   help="how many GAME UNITS the tile covers. This is the "
                        "physical size of the band: the spectrum is scaled to it")
    p.add_argument("--wind", type=float, default=8.0,
                   help="wind speed in metres per second, which is what decides "
                        "the largest wave")
    p.add_argument("--wind-dir", type=float, default=30.0, help="degrees")
    p.add_argument("--steepness", type=float, default=0.35,
                   help="RMS slope the field is normalised to: how strongly the "
                        "shape is felt, as opposed to what shape it is")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--units-per-metre", type=float, default=UNITS_PER_METRE)
    p.add_argument("--out", help="a .png")
    p.add_argument("--selftest", action="store_true")
    args = p.parse_args(argv[1:])

    if args.selftest:
        return selftest()

    if not args.out:
        p.error("--out is needed")

    wrong = check_band(args.size, args.patch, args.wind, args.units_per_metre)

    if wrong:
        sys.stderr.write("oceanfft: this band would repeat: %s\n" % wrong)
        return 1

    normal, _ = build(args.size, args.patch, args.wind, args.wind_dir,
                      args.steepness, args.seed, args.units_per_metre)
    write_png(args.out, normal)

    print("%s: %dx%d, %g units across, wind %g m/s at %g degrees"
          % (args.out, args.size, args.size, args.patch, args.wind, args.wind_dir))

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
