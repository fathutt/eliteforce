#!/usr/bin/env python3
"""Icons: SVG in the tree, atlases in the game.

WHAT THIS IS FOR. The interface is being redrawn with no retail art in it at
all, which makes it the first subsystem that can be looked at without an
installed game - and it means every icon has to come from a file we own. There
will be a lot of them: weapons, items, force powers, and whatever the head-up
display grows.

SVG IS THE AUTHORING FORMAT AND NEVER REACHES THE GAME. It is baked here, the
way glyphs are, because a renderer at runtime costs a dependency, rasterises
while the game is running, and makes one texture per icon per size - three for
the same weapon shown in the head-up display, in a list and on the datapad. An
atlas costs none of that.

TWO ATLASES, AND THE SPLIT IS BY QUESTION RATHER THAN BY CONVENIENCE.

    assets/icons/shape/     a silhouette; colour says the state
    assets/icons/colour/    recognised BY colour, not by shape

A shape icon goes into an MSDF atlas: one texture, crisp at any size because a
distance field resolves rather than samples, and the colour comes from the style
- so an active, an inactive and an unavailable force power are one icon and
three rules, not three files.

A colour icon goes into an ordinary RGBA atlas, because a distance field carries
form and not a palette. That atlas has a resolution and will soften if it is
scaled far past it, which is the honest cost of keeping the colours: it is right
for a weapon at a fixed size in a corner and wrong for a tick beside MSDF text.

Which atlas an icon belongs to is decided by WHICH FOLDER IT IS IN. Not by
anything inside the file: a folder is visible in the tree, visible in a diff, and
needs no parse to read.

WHAT SVG IS ACCEPTED: <path d="..."> and nothing else, with the commands
M L H V C S Q T A Z. Gradients, filters, text and strokes are refused BY NAME
rather than approximated, because the failure that matters here is not a crash -
it is an icon that reached the atlas looking almost like the one that was drawn.
Same bargain tools/ui/menu2rml.py makes with .menu files.
"""

import argparse
import math
import os
import re
import sys
import xml.etree.ElementTree as ET

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "fontgen"))

import svgpath                                          # noqa: E402
import msdf                                             # noqa: E402

SVG_NS = "{http://www.w3.org/2000/svg}"

# Everything an icon may be made of. Anything else is named and refused - see
# the note at the top about why approximating is worse than stopping.
ALLOWED = ("svg", "path", "g", "title", "desc", "defs", "metadata")


class IconError(ValueError):
    pass


def view_box(root):
    """The drawing's own coordinate box.

    Required rather than defaulted. Without one an icon's size depends on
    whatever width and height the drawing program happened to write, and two
    icons authored on different days would land in the atlas at different
    scales - which reads as one of them being drawn wrong.
    """
    box = root.get("viewBox")

    if not box:
        raise IconError("no viewBox; an icon has to say what box it is drawn in")

    parts = [float(v) for v in re.split(r"[ ,]+", box.strip())]

    if len(parts) != 4 or parts[2] <= 0 or parts[3] <= 0:
        raise IconError("viewBox %r is not four numbers with a positive size" % box)

    return parts


def read_icon(path):
    """One SVG file as (viewBox, [(subpaths, fill)])."""
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as err:
        raise IconError("not XML: %s" % err)

    if not root.tag.endswith("svg"):
        raise IconError("root element is %s, not <svg>" % root.tag)

    box = view_box(root)
    shapes = []

    for element in root.iter():
        tag = element.tag.replace(SVG_NS, "")

        if tag not in ALLOWED:
            raise IconError(
                "<%s> is not something this reads. Icons are paths: convert "
                "shapes, strokes and text to paths in the drawing program, "
                "which is a lossless operation and leaves one thing to bake "
                "rather than a rendering model to reimplement." % tag)

        if tag != "path":
            continue

        d = element.get("d")

        if not d:
            raise IconError("a <path> with no d attribute")

        fill = (element.get("fill") or "#ffffff").strip()

        if fill.lower() in ("none",):
            continue

        if fill.startswith("url("):
            raise IconError(
                "fill %r is a gradient or a pattern. An icon is flat colour "
                "here; a gradient belongs in the style sheet, where it can "
                "change with a theme." % fill)

        shapes.append((svgpath.parse(d), fill))

    if not shapes:
        raise IconError("no filled paths")

    return box, shapes


def rgb_of(fill):
    """#rgb, #rrggbb or a handful of names, as three floats."""
    named = {"white": "#ffffff", "black": "#000000", "red": "#ff0000",
             "green": "#008000", "blue": "#0000ff", "yellow": "#ffff00"}

    fill = named.get(fill.lower(), fill)

    if not fill.startswith("#"):
        raise IconError("fill %r is not a hex colour" % fill)

    digits = fill[1:]

    if len(digits) == 3:
        digits = "".join(c * 2 for c in digits)

    if len(digits) != 6:
        raise IconError("fill %r is not #rgb or #rrggbb" % fill)

    return tuple(int(digits[i:i + 2], 16) / 255.0 for i in (0, 2, 4))


def flatten(subpaths, tolerance):
    """Subpaths as closed polygons, in the icon's own coordinates.

    The polygon is the list of segment endpoints, walked cyclically. That works
    because svgpath.parse ends every subpath where it began, so the point the
    first segment starts from is the point the last one ends at - and a segment
    carries its end and not its start.
    """
    out = []

    for _closed, segments in subpaths:
        if not segments:
            continue

        points = []
        px, py = segments[-1][-2], segments[-1][-1]

        for seg in segments:
            if seg[0] == "L":
                points.append((seg[1], seg[2]))
                px, py = seg[1], seg[2]
            else:
                _, c1x, c1y, c2x, c2y, ex, ey = seg
                flat = msdf.flatten_cubic((px, py), (c1x, c1y), (c2x, c2y),
                                          (ex, ey), tolerance)
                points.extend(flat if flat else [(ex, ey)])
                px, py = ex, ey

        if len(points) >= 3:
            out.append(points)

    return out



def contours_of(subpaths, tolerance):
    """The same subpaths in the shape msdf.py works in: contours of edges.

    An edge is a polyline plus a channel mask, and a curve stays ONE edge no
    matter how many straight pieces it was cut into. That is not tidiness: the
    corner detector compares the direction an edge leaves with the direction the
    next one arrives at, and a curve chopped into forty edges has thirty-nine
    joins that all look very slightly like corners.
    """
    contours = []

    for _closed, segments in subpaths:
        if not segments:
            continue

        edges = []
        px, py = segments[-1][-2], segments[-1][-1]

        for seg in segments:
            if seg[0] == "L":
                if (seg[1], seg[2]) != (px, py):
                    edges.append(([(px, py), (seg[1], seg[2])], msdf.WHITE))
                px, py = seg[1], seg[2]
            else:
                _, c1x, c1y, c2x, c2y, ex, ey = seg
                flat = msdf.flatten_cubic((px, py), (c1x, c1y), (c2x, c2y),
                                          (ex, ey), tolerance)
                if len(flat) >= 1:
                    edges.append(([(px, py)] + flat, msdf.WHITE))
                px, py = ex, ey

        if edges:
            contours.append(edges)

    return contours


def polygon_edges(polygons):
    """Every polygon side as four arrays of endpoints."""
    ax, ay, bx, by = [], [], [], []

    for points in polygons:
        for i in range(len(points)):
            x0, y0 = points[i]
            x1, y1 = points[(i + 1) % len(points)]
            ax.append(x0); ay.append(y0)
            bx.append(x1); by.append(y1)

    return (np.array(ax), np.array(ay), np.array(bx), np.array(by))


def inside(px, py, ax, ay, bx, by):
    """Is each point inside the outline, by the non-zero winding rule.

    NON-ZERO, WHICH IS NOT WHAT THE FONT ATLAS USES, and the difference is worth
    the second implementation. msdf.py fills even-odd, which is safe for a glyph
    because a glyph's contours do not overlap. An icon's do, constantly: an X is
    two bars crossing, a plus is two, a no-entry sign is a bar over a ring. Under
    even-odd every one of those comes out with its middle punched away, silently
    and only where the shapes cross.

    Non-zero is also what SVG means by default, so a drawing that looks right in
    the program it was drawn in looks right here. A hole is still a hole: it is a
    subpath wound the other way, which is what every drawing program writes.

    Shape is (points, segments) internally, so this is the memory bound of the
    whole tool - deliberately, because the alternative is a scanline fill with a
    sorted active-edge list and this is nine lines.
    """
    y0 = ay[None, :]
    y1 = by[None, :]
    x0 = ax[None, :]
    x1 = bx[None, :]

    at_y = py[:, None]
    at_x = px[:, None]

    # A ray to +x. An edge counts once, at the end that is not on the ray, so a
    # vertex shared by two edges is not counted twice.
    up = (y0 <= at_y) & (y1 > at_y)
    down = (y1 <= at_y) & (y0 > at_y)
    active = up | down

    denom = np.where(np.abs(y1 - y0) < 1e-12, 1e-12, y1 - y0)
    crossing = active & (x0 + (at_y - y0) * (x1 - x0) / denom > at_x)

    return (np.count_nonzero(up & crossing, axis=1)
            - np.count_nonzero(down & crossing, axis=1)) != 0


def rasterise(polygons, width, height, box, samples):
    """Coverage in 0..1, by supersampling the winding rule above.

    Supersampled rather than analytic. An analytic scanline fill is more
    accurate and needs the polygons sorted, clipped and merged; this is a few
    lines. For the colour atlas the coverage IS the picture, so the sample count
    is the quality knob and it is named rather than assumed.
    """
    vx, vy, vw, vh = box
    cover = np.zeros((height, width), dtype=np.float32)

    if not polygons:
        return cover

    ax, ay, bx, by = polygon_edges(polygons)

    if not len(ax):
        return cover

    step = 1.0 / samples

    for sy in range(samples):
        ys = (np.arange(height) + (sy + 0.5) * step) / height * vh + vy

        for sx in range(samples):
            xs = (np.arange(width) + (sx + 0.5) * step) / width * vw + vx

            gx, gy = np.meshgrid(xs, ys)
            lit = inside(gx.reshape(-1), gy.reshape(-1), ax, ay, bx, by)
            cover += lit.reshape(height, width).astype(np.float32)

    return cover / float(samples * samples)


# --- one icon, two ways of being drawn -------------------------------------
#
# Both start from the same place: the drawing's viewBox is fitted into a square
# of --size texels, the LONGER side filling it, so a wide icon and a tall one
# come out the same visual weight rather than the same width. Then a margin of
# PAD texels all round.
#
# The margin is not decoration. A distance field has to keep saying "outside"
# for a few texels past the outline or the antialiasing runs into the edge of
# the sprite and the shape gets a flat side. The colour atlas does not need it
# and gets it anyway, so that the two atlases place an icon identically and a
# file can move between the folders without the layout moving with it.

PAD = 4


def icon_grid(box, size):
    """(width, height, scale) for one icon, margin included."""
    _vx, _vy, vw, vh = box
    scale = float(size) / max(vw, vh)

    width = int(round(vw * scale)) + 2 * PAD
    height = int(round(vh * scale)) + 2 * PAD

    return width, height, scale


def icon_rgba(box, shapes, size, samples):
    """The colour atlas's picture of one icon: height x width x 4, 0..1.

    Painted in document order, source over. Straight alpha rather than
    premultiplied, because that is what the engine's 2D path blends and what an
    image viewer shows when somebody opens the atlas to see what went wrong.
    """
    width, height, scale = icon_grid(box, size)
    vx, vy, vw, vh = box

    # The margin, expressed as a wider viewBox: the drawing does not move, the
    # window around it grows.
    margin_x = PAD / scale
    margin_y = PAD / scale
    outer = (vx - margin_x, vy - margin_y, vw + 2 * margin_x, vh + 2 * margin_y)

    tolerance = 1.0 / max(scale * samples, 1e-6)

    acc_rgb = np.zeros((height, width, 3), dtype=np.float32)
    acc_a = np.zeros((height, width), dtype=np.float32)

    for subpaths, fill in shapes:
        cover = rasterise(flatten(subpaths, tolerance), width, height, outer, samples)
        red, green, blue = rgb_of(fill)

        # Over, premultiplied while compositing because that is the form the
        # operator is written in; undone at the end.
        keep = 1.0 - cover
        acc_rgb *= keep[:, :, None]
        acc_rgb += cover[:, :, None] * np.array([red, green, blue], dtype=np.float32)
        acc_a = cover + acc_a * keep

    out = np.zeros((height, width, 4), dtype=np.float32)
    lit = acc_a > 1e-6
    out[:, :, :3][lit] = acc_rgb[lit] / acc_a[lit][:, None]
    out[:, :, 3] = acc_a

    return out


def contour_area(edges):
    """Twice the signed area a contour encloses. Sign is what is wanted."""
    total = 0.0

    for points, _colour in edges:
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            total += x0 * y1 - x1 * y0

    return total


def icon_msdf(box, shapes, size, px_range):
    """The shape sheet's three distance fields for one icon.

    The fills are read for whether a path is drawn at all and then thrown away.
    A shape icon has no colours: it has an outline, and the style sheet says
    what colour that outline is today. An icon in this folder with two fills in
    it is drawn as one silhouette, which is the honest answer rather than a
    guess about which colour was meant.

    CONTOURS ARE COMBINED ONE AT A TIME, and this is the part that is not
    obvious. A distance field built from every edge at once is wrong wherever
    two contours OVERLAP: at the middle of an X the nearest edge belongs to a
    bar the point is deep inside, and the field reports the small distance to
    that edge with the sign of "inside" - which is right - but the three
    channels were coloured on two different contours and their median comes out
    of the wrong one. The visible result is a dark cross through the middle of
    the X, and only there.

    So each contour gets its own field and they are combined as solids: solids
    unioned, which is the smaller signed distance, and holes cut out of the
    result, which is the larger of it and the hole turned inside out. That is
    ordinary constructive geometry and it is exact - the field of a union is the
    union of the fields.

    Which contours are holes is decided by winding, against the LARGEST contour.
    SVG's non-zero rule does not privilege a direction: a drawing can be wound
    entirely one way or entirely the other and mean the same picture, and only
    the relative direction of an inner contour says it is a hole. The largest
    contour is the outermost one in every icon anybody draws.
    """
    width, height, scale = icon_grid(box, size)
    vx, vy, _vw, _vh = box

    tolerance = 1.0 / max(scale, 1e-6)

    contours = []
    for subpaths, _fill in shapes:
        contours.extend(contours_of(subpaths, tolerance))

    field = np.full((height, width, 3), 0.5, dtype=np.float32)

    if not contours:
        return field

    for edges in contours:
        msdf.colour_contour(edges)

    # Texel centres, in the drawing's coordinates. PAD texels of margin is a
    # shift of PAD/scale in those coordinates.
    xs = (np.arange(width) + 0.5 - PAD) / scale + vx
    ys = (np.arange(height) + 0.5 - PAD) / scale + vy
    gx, gy = np.meshgrid(xs, ys)
    px = gx.reshape(-1)
    py = gy.reshape(-1)

    areas = [contour_area(edges) for edges in contours]
    outward = 1.0 if max(areas, key=abs) > 0.0 else -1.0

    solid = None
    holes = []

    for edges, area in zip(contours, areas):
        ax, ay, bx, by, mask = msdf.segments_of([edges])

        if not len(ax):
            continue

        distance = msdf.distances_to_segments(px, py, ax, ay, bx, by)
        sign = np.where(inside(px, py, ax, ay, bx, by), -1.0, 1.0)

        own = np.empty((len(px), 3), dtype=np.float64)

        for channel in range(3):
            bit = 1 << channel
            selected = (mask & bit) != 0
            nearest = (np.min(distance[:, selected], axis=1) if np.any(selected)
                       else np.min(distance, axis=1))
            own[:, channel] = sign * nearest

        if area * outward >= 0.0:
            solid = own if solid is None else np.minimum(solid, own)
        else:
            holes.append(own)

    if solid is None:
        return field

    for hole in holes:
        solid = np.maximum(solid, -hole)

    rng = px_range / scale

    for channel in range(3):
        norm = np.clip(0.5 - solid[:, channel] / rng, 0.0, 1.0)
        field[:, :, channel] = norm.reshape(height, width)

    return field



# --- the atlases -----------------------------------------------------------

# Both sheets are laid out on shelves, tallest first, a texel apart. The gap is
# for the sampler: a quad drawn across a sprite's full width reads half a texel
# outside it at each edge, and with no gap that half texel is the neighbour.
GUTTER = 1

# What the shader antialiases across, in texels, and it is not a preference:
# msdf.frag has the same number as a constant, because a specialization constant
# there would mean touching the pipeline's specialization accounting for a value
# every atlas we ship agrees on. See MSDF_PIXEL_RANGE in tr_font_sdf.cpp.
PX_RANGE = 4.0

SHEETS = (
    # folder    sheet name           what a sprite in it is
    ("shape",  "df3-icons-shape",  "msdf"),
    ("colour", "df3-icons-colour", "rgba"),
)


def sprite_name(relative):
    """assets/icons/shape/hud/health.svg -> icon-hud-health.

    The folder that chose the atlas is not in the name. Which sheet an icon
    lives in is this tool's business; a document asks for an icon by what it is
    a picture of, and moving one between the folders must not rewrite the
    documents that use it. That is also why the names have to be unique across
    both sheets, which is checked rather than hoped for.
    """
    stem = os.path.splitext(relative)[0]

    return "icon-" + stem.replace(os.sep, "-").replace("/", "-").replace("_", "-")


def choose_width(icons, limit):
    """The power-of-two width that wastes least, up to the limit.

    Not the limit itself. A handful of icons packed into the widest sheet
    allowed makes one long row and a mostly empty texture, and the waste is
    real memory - so the width is a result of the packing rather than an input
    to it, and only the ceiling is a setting.
    """
    best = None

    width = 64
    while width <= limit:
        try:
            height = pack(icons, width)
        except IconError:
            width *= 2
            continue

        # Least area, and on a tie the squarest: several widths often waste
        # exactly the same number of texels, and a long thin sheet is the worse
        # of them - it mips down to a line.
        score = (width * height, abs(width - height))

        if best is None or score < best[0]:
            best = (score, width, height)

        width *= 2

    if best is None:
        raise IconError("no icon sheet up to %d texels wide fits these icons" % limit)


    return best[1], best[2]


def pack(icons, atlas_width):
    """Place every icon on a shelf. Returns the atlas height."""
    order = sorted(range(len(icons)), key=lambda i: -icons[i]["h"])

    x = y = shelf = 0

    for i in order:
        icon = icons[i]

        if icon["w"] + 2 * GUTTER > atlas_width:
            raise IconError("%s is %d texels wide, wider than the %d texel atlas"
                            % (icon["name"], icon["w"], atlas_width))

        if x + icon["w"] + GUTTER > atlas_width:
            x = 0
            y += shelf + GUTTER
            shelf = 0

        icon["x"] = x
        icon["y"] = y
        x += icon["w"] + GUTTER
        shelf = max(shelf, icon["h"])

    height = y + shelf

    # A power of two. Not required by Vulkan, but it keeps the atlas the same
    # shape on every driver and makes a mip chain exact.
    pot = 1
    while pot < height:
        pot *= 2

    return pot


def build_sheet(folder, kind, size, samples, atlas_width):
    """Every SVG under one folder, packed. Returns (image, [placements])."""
    if not os.path.isdir(folder):
        return None, []

    found = []
    for base, _dirs, files in os.walk(folder):
        for name in sorted(files):
            if name.lower().endswith(".svg"):
                full = os.path.join(base, name)
                found.append((os.path.relpath(full, folder), full))

    found.sort()

    if not found:
        return None, []

    icons = []
    for relative, full in found:
        try:
            box, shapes = read_icon(full)
        except IconError as err:
            raise IconError("%s: %s" % (os.path.relpath(full, ROOT), err))

        if kind == "msdf":
            picture = icon_msdf(box, shapes, size, PX_RANGE)
        else:
            picture = icon_rgba(box, shapes, size, samples)

        icons.append({
            "name": sprite_name(relative),
            "file": os.path.relpath(full, ROOT),
            "picture": picture,
            "w": picture.shape[1],
            "h": picture.shape[0],
        })

    width, height = choose_width(icons, atlas_width)
    pack(icons, width)
    channels = 3 if kind == "msdf" else 4

    # Cleared to nought, and for the distance field that is a decision rather
    # than a default: one half is the value that means "exactly on the outline",
    # so an empty field painted with it draws a hairline everywhere two sprites
    # meet.
    atlas = np.zeros((height, width, channels), dtype=np.float32)

    for icon in icons:
        atlas[icon["y"]:icon["y"] + icon["h"],
              icon["x"]:icon["x"] + icon["w"], :] = icon["picture"]

    return atlas, icons


def write_png(path, atlas):
    from PIL import Image

    mode = "RGB" if atlas.shape[2] == 3 else "RGBA"
    data = (np.clip(atlas, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)

    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.fromarray(data, mode).save(path)


def write_rcss(path, sheets):
    """The sprite sheets, as RmlUi reads them.

    Generated rather than written by hand because the numbers in it are the
    packer's: a sprite's rectangle is where the packer happened to put it, and
    adding one icon moves several others. Nothing else belongs in this file -
    what an icon looks like in a particular place is a rule in a hand-written
    style sheet, and this one only says where the pictures are.
    """
    out = []
    out.append("/* Generated by tools/iconsgen/icons.py. Do not edit: add or")
    out.append(" * change an SVG under assets/icons and run the tool again. */")

    for name, kind, image, icons in sheets:
        out.append("")
        out.append("@spritesheet %s" % name)
        out.append("{")
        # Relative to this style sheet, which lives in rml/ beside the
        # documents; the atlases live in icons/ beside it.
        out.append("\tsrc: ../%s;" % image)
        out.append("\tresolution: 1x;")
        out.append("")

        for icon in icons:
            # px and not dp, and the difference matters to a reader rather
            # than to RmlUi: these four numbers are texels of the sheet, not
            # lengths on the screen. RmlUi reads the number and ignores the
            # unit here, so dp would parse and would say something false.
            out.append("\t%s: %dpx %dpx %dpx %dpx;"
                       % (icon["name"], icon["x"], icon["y"], icon["w"], icon["h"]))

        out.append("}")

    out.append("")

    os.makedirs(os.path.dirname(path), exist_ok=True)

    with open(path, "w") as handle:
        handle.write("\n".join(out))


def write_header(path, sheets):
    """The same rectangles, as the ENGINE reads them.

    RmlUi gets its sprites from the style sheet above. The engine draws a few
    things itself - the pointer, and whatever the head-up display comes to want -
    and those go through re.DrawStretchPic, which takes texture coordinates
    rather than a sprite name. So the packer's numbers have to reach C as well.

    Generated from the same walk that writes the style sheet, in the same run,
    for the reason that file is generated: a sprite's rectangle is wherever the
    packer put it, and adding one icon moves several others. Two hand-kept copies
    of a number nobody chose is two copies that drift.

    Texture coordinates and not pixels. The C side would otherwise need the
    atlas's size to divide by, which is a second thing to fetch and a second
    thing to get wrong - and the atlas size is already fixed at the moment this
    is written.
    """
    out = []
    out.append("/*")
    out.append(" * Generated by tools/iconsgen/icons.py. Do not edit: add or change")
    out.append(" * an SVG under assets/icons and run the tool again.")
    out.append(" *")
    out.append(" * Texture coordinates, so a caller needs nothing but the handle of")
    out.append(" * the sheet's material and these four numbers.")
    out.append(" */")
    out.append("")
    out.append("#pragma once")
    out.append("")
    out.append("typedef struct {")
    out.append("\tconst char\t*name;\t// the sprite, as a style sheet would name it")
    out.append("\tconst char\t*material;\t// the sheet it is on")
    out.append("\tfloat\t\ts1, t1, s2, t2;")
    out.append("} df3IconSprite_t;")
    out.append("")
    out.append("static const df3IconSprite_t df3_icon_sprites[] = {")

    for _name, _kind, image, icons in sheets:
        # icons/<folder>.png -> the material the .shader file declares
        material = "icons/" + os.path.splitext(os.path.basename(image))[0]

        for icon in icons:
            width = float(icon["atlasW"])
            height = float(icon["atlasH"])

            out.append("\t{ \"%s\", \"%s\", %.8ff, %.8ff, %.8ff, %.8ff },"
                       % (icon["name"].replace("icon-", ""), material,
                          icon["x"] / width, icon["y"] / height,
                          ( icon["x"] + icon["w"] ) / width,
                          ( icon["y"] + icon["h"] ) / height))

    out.append("};")
    out.append("")

    os.makedirs(os.path.dirname(path), exist_ok=True)

    with open(path, "w") as handle:
        handle.write("\n".join(out))


def build(out_dir, rcss_path, header_path, size, samples, atlas_width, quiet=False):
    sheets = []
    seen = {}

    for folder, sheet, kind in SHEETS:
        atlas, icons = build_sheet(os.path.join(ROOT, "assets", "icons", folder),
                                   kind, size, samples, atlas_width)

        if atlas is None:
            continue

        for icon in icons:
            if icon["name"] in seen:
                raise IconError(
                    "%s and %s are both %s. A sprite name is what documents ask "
                    "for and it cannot mean two pictures."
                    % (seen[icon["name"]], icon["file"], icon["name"]))
            seen[icon["name"]] = icon["file"]

        for icon in icons:
            icon["atlasW"] = atlas.shape[1]
            icon["atlasH"] = atlas.shape[0]

        image = "icons/%s.png" % folder
        write_png(os.path.join(out_dir, "%s.png" % folder), atlas)
        sheets.append((sheet, kind, image, icons))

        if not quiet:
            print("%-6s %2d icon(s), atlas %dx%d"
                  % (folder, len(icons), atlas.shape[1], atlas.shape[0]))

    if not sheets:
        raise IconError("no SVG under assets/icons")

    write_rcss(rcss_path, sheets)
    write_header(header_path, sheets)

    if not quiet:
        print("wrote %s" % os.path.relpath(rcss_path, ROOT))
        print("wrote %s" % os.path.relpath(header_path, ROOT))

    return sheets


# --- selftest --------------------------------------------------------------
#
# Every check here is one somebody could get wrong quietly. An icon that comes
# out slightly the wrong shape does not crash, does not warn, and looks fine at
# the size it was drawn at - so what is checked is not "does it run" but "is
# this pixel the colour that was asked for, and is that one not".

SQUARE = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">'
          '<path fill="%s" d="M20 20 H80 V80 H20 Z"/></svg>')

# The inner square is wound the other way round, which is what makes it a hole
# under the non-zero rule - and what every drawing program writes.
DONUT = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">'
         '<path fill="#ffffff" d="M0 0 H100 V100 H0 Z M25 25 V75 H75 V25 Z"/></svg>')

# Two bars crossing, wound the same way. Under even-odd the middle would be a
# hole; under non-zero it is ink, which is what an X looks like.
#
# Diagonal, and that is not decoration: an axis-aligned plus does not reproduce
# the distance-field artefact this fixture exists to catch. At a right-angled
# crossing the nearest edges are all axis-aligned and the median survives; at a
# diagonal one it does not. This is assets/icons/shape/close.svg, which is where
# the artefact was first seen.
CROSS = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">'
         '<path fill="#ffffff" d="M12.34 23.66 L76.34 87.66 L87.66 76.34 L23.66 12.34 Z'
         ' M76.34 12.34 L12.34 76.34 L23.66 87.66 L87.66 23.66 Z"/></svg>')


def _read_inline(text):
    import tempfile

    with tempfile.NamedTemporaryFile("w", suffix=".svg", delete=True) as handle:
        handle.write(text)
        handle.flush()
        return read_icon(handle.name)


def _refuses(text, wanted):
    try:
        _read_inline(text)
    except IconError as err:
        if wanted in str(err):
            return True
        raise AssertionError("refused for the wrong reason: %s" % err)

    raise AssertionError("accepted something it should not have: %s" % wanted)


def selftest():
    size = 64

    # --- flatten keeps the first cubic sample (MIG-17) ----------------------
    cubic = [(True, [("C", 86.0, 73.0, 70.0, 85.0, 50.0, 92.0), ("L", 14.0, 52.0)])]
    expected_flat = msdf.flatten_cubic((14.0, 52.0), (86.0, 73.0), (70.0, 85.0),
                                       (50.0, 92.0), 0.25)
    got_pts = flatten(cubic, 0.25)[0]
    assert got_pts[0] == expected_flat[0], "flatten dropped the first cubic sample"

    # --- the colour atlas draws what the fill says --------------------------
    box, shapes = _read_inline(SQUARE % "#ff8000")
    rgba = icon_rgba(box, shapes, size, samples=4)

    height, width = rgba.shape[0], rgba.shape[1]
    assert (width, height) == (size + 2 * PAD, size + 2 * PAD), (width, height)

    middle = rgba[height // 2, width // 2]
    assert middle[3] > 0.99, "the middle of a filled square is not opaque: %r" % middle
    assert abs(middle[0] - 1.0) < 0.01 and abs(middle[1] - 0.5) < 0.02 \
        and middle[2] < 0.01, "the fill colour did not survive: %r" % middle

    # The margin is empty. If it were not, the sprite rectangle would be
    # reporting a size the picture does not fill.
    assert rgba[0, 0, 3] == 0.0 and rgba[-1, -1, 3] == 0.0, "the margin has ink in it"

    # A quarter of the way in is outside the square - the path is inset 20 in a
    # box of 100 - so this is the check that the viewBox is being honoured
    # rather than the path being stretched to fill the sprite.
    quarter = rgba[height // 2, PAD + size // 10, 3]
    assert quarter < 0.01, "the drawing was stretched to the sprite: %r" % quarter

    # --- a hole is a hole, and the margin is really there -------------------
    #
    # The donut's outer square fills its whole viewBox, so this is also the one
    # drawing that can tell a margin from an accident: with no margin the corner
    # of the sprite would be ink.
    box, shapes = _read_inline(DONUT)
    rgba = icon_rgba(box, shapes, size, samples=4)

    assert rgba[rgba.shape[0] // 2, rgba.shape[1] // 2, 3] < 0.01, "the donut has no hole"
    assert rgba[PAD + 2, PAD + 2, 3] > 0.99, "the donut has no donut"

    # And two shapes wound the same way overlap into ink rather than into a
    # hole. This is the check that says the rule is non-zero and not even-odd,
    # and it is the difference between a plus sign and a plus sign with its
    # middle missing.
    box, shapes = _read_inline(CROSS)
    crossed = icon_rgba(box, shapes, size, samples=4)

    assert crossed[crossed.shape[0] // 2, crossed.shape[1] // 2, 3] > 0.99, \
        "two bars crossing punched a hole in each other"

    assert PAD >= 2, "the margin is too thin to be worth having"
    assert rgba[0, 0, 3] < 0.01 and rgba[PAD - 2, PAD - 2, 3] < 0.01, \
        "a drawing that fills its viewBox reaches the corner of the sprite"

    # --- the shape atlas puts the outline at one half -----------------------
    box, shapes = _read_inline(SQUARE % "#ffffff")
    field = icon_msdf(box, shapes, size, PX_RANGE)

    def median_at(row, column):
        red, green, blue = field[row, column]
        return max(min(red, green), min(max(red, green), blue))

    height, width = field.shape[0], field.shape[1]

    assert median_at(height // 2, width // 2) > 0.9, "the inside of the field is not inside"
    assert median_at(0, 0) < 0.1, "the corner of the field is not outside"

    # The edge of the square is at 20 of a 100 wide box, so in texels it is at
    # 0.2 * size + PAD, and a texel's CENTRE is half a texel along from its
    # index. The field has to cross one half between the texel either side of
    # that, which is the whole contract with the shader - and it is checked as a
    # crossing rather than as a value at one index, because a value at an index
    # is only near a half by however much that index was rounded.
    crossing = 0.2 * size + PAD - 0.5
    left = int(math.floor(crossing))
    row = height // 2

    assert median_at(row, left) < 0.5 < median_at(row, left + 1), \
        "the outline is not between texels %d and %d: %r, %r" \
        % (left, left + 1, median_at(row, left), median_at(row, left + 1))

    # And it crosses at the rate the shader antialiases at. One texel of
    # distance is one PX_RANGEth of the field's whole range, by definition of
    # what the range means - so this is the check that ties the number in this
    # file to msdf_range in msdf.frag. Get it wrong and nothing fails: the text
    # and the icons simply come out soft, or hard, and stay that way.
    step = float(median_at(row, left + 1) - median_at(row, left))
    assert abs(step - 1.0 / PX_RANGE) < 0.1 / PX_RANGE, \
        "one texel moves the field by %.4f, not by the %.4f a range of %g means" \
        % (step, 1.0 / PX_RANGE, PX_RANGE)

    # A corner is the reason there are three channels at all: one of them has to
    # disagree there, or the corner comes out round.
    spread = 0.0
    for row in range(left, left + 2):
        for column in range(left, left + 2):
            texel = field[row, column]
            spread = max(spread, float(max(texel) - min(texel)))

    assert spread > 0.01, "the three channels agree at a corner"

    # The field fills by the same rule the picture does. Without this the shape
    # sheet would draw an X with its middle cut out while the colour sheet drew
    # it whole, and the two would disagree about the same file.
    # A window rather than one texel, because the artefact this catches is a
    # LINE: where two contours overlap, a field built from all their edges at
    # once takes its median from the wrong contour, and what shows up is a dark
    # hairline through the middle of the X. One sample in the centre walks
    # straight past it.
    crossed = icon_msdf(*_read_inline(CROSS), size, PX_RANGE)
    half = crossed.shape[0] // 2
    window = crossed[half - 3:half + 4, half - 3:half + 4]
    medians = np.median(window, axis=2)

    assert medians.min() > 0.9, \
        "the field thins where two bars cross: %.3f at the worst texel" % medians.min()

    # And a hole is cut out of the field rather than added to it. Without this
    # the sheet would draw a solid disc where the picture has a ring, and the
    # colour sheet would draw the ring - the two disagreeing about one file.
    ring = icon_msdf(*_read_inline(DONUT), size, PX_RANGE)
    half = ring.shape[0] // 2

    assert np.median(ring[half, half]) < 0.1, "the field filled the donut's hole in"
    assert np.median(ring[PAD + 2, PAD + 2]) > 0.9, "the field lost the donut"

    # --- the range is the shader's number, not ours -------------------------
    #
    # PX_RANGE is only meaningful if the shader antialiases across the same
    # number of texels the field was built over, and nothing at runtime can
    # notice a disagreement: the icons would come out soft or hard and stay
    # that way. So the two are read out of the source and compared here, which
    # is the only place all three are in the same room.
    for source, pattern in (
            (os.path.join("assets", "shaders", "glsl", "msdf.frag"),
             r"const\s+float\s+msdf_range\s*=\s*([0-9.]+)"),
            (os.path.join("src", "render", "vulkan", "dffont_format.h"),
             r"kDf3DffontMsdfRange\s*=\s*([0-9.]+)f")):
        with open(os.path.join(ROOT, source)) as handle:
            found = re.search(pattern, handle.read())

        assert found, "%s no longer says what range it uses" % source
        assert abs(float(found.group(1)) - PX_RANGE) < 1e-6, \
            "%s antialiases over %s texels, the atlases are built over %g" \
            % (source, found.group(1), PX_RANGE)

    # --- what it refuses ----------------------------------------------------
    _refuses('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10">'
             '<rect width="10" height="10"/></svg>', "<rect>")
    _refuses('<svg xmlns="http://www.w3.org/2000/svg">'
             '<path d="M0 0 H1 V1 Z"/></svg>', "viewBox")
    _refuses('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10">'
             '<path fill="url(#g)" d="M0 0 H1 V1 Z"/></svg>', "gradient")
    _refuses('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10">'
             '<path fill="none" d="M0 0 H1 V1 Z"/></svg>', "no filled paths")

    # --- the packer leaves a gap -------------------------------------------
    boxes = [{"name": "icon-%d" % i, "w": 20 + (i % 5) * 7, "h": 10 + (i % 3) * 11}
             for i in range(40)]
    atlas_height = pack(boxes, 128)

    assert atlas_height & (atlas_height - 1) == 0, "the atlas is not a power of two high"

    for i, a in enumerate(boxes):
        assert a["x"] + a["w"] <= 128, "%s runs off the atlas" % a["name"]
        assert a["y"] + a["h"] <= atlas_height, "%s runs off the bottom" % a["name"]

        for b in boxes[i + 1:]:
            apart = (a["x"] + a["w"] + GUTTER <= b["x"] or
                     b["x"] + b["w"] + GUTTER <= a["x"] or
                     a["y"] + a["h"] + GUTTER <= b["y"] or
                     b["y"] + b["h"] + GUTTER <= a["y"])
            assert apart, "%s and %s are not a texel apart" % (a["name"], b["name"])

    # --- a name means one picture ------------------------------------------
    assert sprite_name(os.path.join("hud", "force_speed.svg")) == "icon-hud-force-speed"

    print("icons: selftest passed")
    return 0


def main(argv):
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--size", type=int, default=64,
                   help="texels the longer side of an icon is drawn at: the "
                        "quality knob for the colour atlas, and for the shape "
                        "atlas the resolution the outline is measured on")
    p.add_argument("--samples", type=int, default=4,
                   help="supersampling for the colour atlas, per axis")
    p.add_argument("--atlas", type=int, default=512, help="atlas width in texels")
    p.add_argument("--out-dir", default=os.path.join(ROOT, "assets", "icons"))
    p.add_argument("--out-rcss", default=os.path.join(ROOT, "assets", "rml", "icons.rcss"))
    p.add_argument("--out-header",
                   default=os.path.join(ROOT, "src", "client", "cl_icons.h"),
                   help="the same rectangles as texture coordinates, for the "
                        "engine's own draws")
    p.add_argument("--check", action="store_true",
                   help="rebuild into a temporary directory and compare rather "
                        "than writing: this is what CI runs, so the checked-in "
                        "atlases cannot drift from the tool that made them")
    p.add_argument("--selftest", action="store_true")
    args = p.parse_args(argv[1:])

    if args.selftest:
        return selftest()

    if args.check:
        import filecmp
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            build(tmp, os.path.join(tmp, "icons.rcss"),
                  os.path.join(tmp, "cl_icons.h"),
                  args.size, args.samples, args.atlas, quiet=True)

            stale = []
            for folder, _sheet, _kind in SHEETS:
                fresh = os.path.join(tmp, "%s.png" % folder)
                if not os.path.isfile(fresh):
                    continue
                have = os.path.join(args.out_dir, "%s.png" % folder)
                if not os.path.isfile(have) or not filecmp.cmp(have, fresh, shallow=False):
                    stale.append("assets/icons/%s.png" % folder)

            # THE TWO TEXT FILES ARE COMPARED AS TEXT, and the PNGs above as
            # bytes, and the difference is not fussiness.
            #
            # .gitattributes says "* text=auto", so what is in the repository is
            # LF and what is in a working tree is whatever the checkout decided.
            # On a tree checked out by Windows git - which is where this is
            # built and shipped from - these two files are CRLF on disk while
            # the generator writes LF, so a byte comparison reports both of them
            # out of date on every run and names a regeneration that would not
            # change a thing. Measured: a full sweep stopped at the tests stage
            # for exactly that and nothing else.
            #
            # A picture has no line endings, so filecmp is right for those.
            def same_text(have, fresh):
                if not os.path.isfile(have):
                    return False

                with open(have, encoding="utf-8", newline=None) as f:
                    a = f.read()
                with open(fresh, encoding="utf-8", newline=None) as f:
                    b = f.read()

                return a == b

            if not same_text(args.out_rcss, os.path.join(tmp, "icons.rcss")):
                stale.append(os.path.relpath(args.out_rcss, ROOT))

            if not same_text(args.out_header, os.path.join(tmp, "cl_icons.h")):
                stale.append(os.path.relpath(args.out_header, ROOT))

            if stale:
                print("out of date, regenerate with tools/iconsgen/icons.py:")
                for name in stale:
                    print("  " + name)
                return 1

            print("the icon atlases match the generator")
            return 0

    try:
        build(args.out_dir, args.out_rcss, args.out_header,
              args.size, args.samples, args.atlas)
    except IconError as err:
        sys.stderr.write("icons: %s\n" % err)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
