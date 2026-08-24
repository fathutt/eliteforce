#!/usr/bin/env python3
"""SVG path data, flattened into polygons.

WHY THERE IS A PARSER HERE AT ALL, rather than a library.

Icons in this project are authored in SVG and never shipped in it: they are
baked into an atlas when the assets are built, the way glyphs are. That means
the only SVG this engine's toolchain ever reads is SVG WE WROTE, so the question
is not "can it read any SVG" - it is "can it read ours, and does it say so
loudly when it cannot".

A general renderer answers the first question and fails the second: handed a
gradient, a filter or a <text> element it draws something reasonable, and the
icon that reaches the atlas is quietly not the icon that was drawn. This reads
paths and refuses everything else by name, which is the same bargain
tools/ui/menu2rml.py makes with .menu files and for the same reason.

WHAT IS SUPPORTED: the path commands, absolute and relative -
M L H V C S Q T A Z - and that is the whole of it. Everything an icon needs and
nothing that needs a rendering model.

Arcs are converted to cubics rather than approximated by the flattener, because
an arc is exact and a flattened arc is not: doing it here means one place knows
the endpoint parameterisation and everything downstream sees curves.
"""

import math
import re


# One token: a command letter, or a number. SVG numbers may run together without
# separators - "10-20" is two of them, and so is "1e-3-4" - so the number
# pattern has to be greedy about exponents and stop before a sign that starts
# the next one.
TOKEN = re.compile(r'[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?')


class PathError(ValueError):
    pass


def tokenize(d):
    pos = 0
    out = []

    for match in TOKEN.finditer(d):
        if match.start() != pos and d[pos:match.start()].strip(', \t\r\n'):
            raise PathError('unexpected %r in path data'
                            % d[pos:match.start()].strip())
        pos = match.end()
        out.append(match.group(0))

    if d[pos:].strip(', \t\r\n'):
        raise PathError('unexpected %r at the end of path data' % d[pos:].strip())

    return out


def arc_to_cubics(x0, y0, rx, ry, phi, large, sweep, x, y):
    """One SVG arc as a list of cubic segments.

    Endpoint to centre parameterisation, straight out of the specification's
    appendix, then one cubic per quarter turn or less. The out-of-range radius
    correction is in the specification too and is not optional: a radius too
    small to reach the endpoint is legal input and means "scale it until it
    does", not "draw nothing".
    """
    if rx == 0 or ry == 0:
        return [(x0, y0, x, y, x, y)]

    rx, ry = abs(rx), abs(ry)
    phi = math.radians(phi % 360.0)
    cos_p, sin_p = math.cos(phi), math.sin(phi)

    dx2, dy2 = (x0 - x) / 2.0, (y0 - y) / 2.0
    x1 = cos_p * dx2 + sin_p * dy2
    y1 = -sin_p * dx2 + cos_p * dy2

    scale = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry)
    if scale > 1.0:
        root = math.sqrt(scale)
        rx *= root
        ry *= root

    num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1
    den = rx * rx * y1 * y1 + ry * ry * x1 * x1
    factor = math.sqrt(max(num / den, 0.0)) if den else 0.0
    if large == sweep:
        factor = -factor

    cx1 = factor * rx * y1 / ry
    cy1 = -factor * ry * x1 / rx

    cx = cos_p * cx1 - sin_p * cy1 + (x0 + x) / 2.0
    cy = sin_p * cx1 + cos_p * cy1 + (y0 + y) / 2.0

    def angle(ux, uy, vx, vy):
        # The signed angle from u to v. atan2 of the cross and the dot, which
        # needs no normalising: both scale by |u||v| and the ratio is what atan2
        # reads.
        return math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)

    theta = angle(1.0, 0.0, (x1 - cx1) / rx, (y1 - cy1) / ry)
    delta = angle((x1 - cx1) / rx, (y1 - cy1) / ry,
                  (-x1 - cx1) / rx, (-y1 - cy1) / ry)

    if not sweep and delta > 0:
        delta -= 2.0 * math.pi
    elif sweep and delta < 0:
        delta += 2.0 * math.pi

    pieces = max(1, int(math.ceil(abs(delta) / (math.pi / 2.0))))
    step = delta / pieces
    # The magic constant of a circular arc as a cubic. Exact for a quarter turn
    # and the standard approximation below it.
    alpha = math.sin(step) * (math.sqrt(4.0 + 3.0 * math.tan(step / 2.0) ** 2) - 1.0) / 3.0

    out = []
    px, py = x0, y0
    for i in range(pieces):
        a0 = theta + i * step
        a1 = a0 + step

        def at(a):
            ex = cos_p * rx * math.cos(a) - sin_p * ry * math.sin(a) + cx
            ey = sin_p * rx * math.cos(a) + cos_p * ry * math.sin(a) + cy
            return ex, ey

        def deriv(a):
            ex = -cos_p * rx * math.sin(a) - sin_p * ry * math.cos(a)
            ey = -sin_p * rx * math.sin(a) + cos_p * ry * math.cos(a)
            return ex, ey

        ex, ey = at(a1)
        d0x, d0y = deriv(a0)
        d1x, d1y = deriv(a1)

        out.append((px + alpha * d0x, py + alpha * d0y,
                    ex - alpha * d1x, ey - alpha * d1y, ex, ey))
        px, py = ex, ey

    return out


def parse(d):
    """Path data as a list of subpaths.

    Each subpath is (closed, [segments]), and a segment is either
    ('L', x, y) or ('C', c1x, c1y, c2x, c2y, x, y). Lines and curves and nothing
    else, so everything downstream has two cases instead of eleven.

    Every subpath ends where it began. A closepath that leaves the pen somewhere
    else gets the closing line written out here, and so does a subpath that
    simply stops - because what reads this fills, and a fill closes whether the
    author did or not. The point of doing it here rather than downstream is that
    the moveto's position is known here and nowhere else: a segment carries its
    end and not its start, so a caller handed an open subpath cannot say where
    the first one started from.
    """
    tokens = tokenize(d)
    i = 0

    subpaths = []
    current = None
    x = y = 0.0
    start_x = start_y = 0.0

    def finish(closed):
        # The subpath, with the line back to its moveto if the pen is not
        # already there. A hair's breadth counts as there: a coordinate written
        # out to six figures does not always come back bit for bit, and a
        # segment a millionth of a unit long is a zero-length edge for every
        # test downstream to trip over.
        nonlocal current
        if current:
            if abs(x - start_x) > 1e-9 or abs(y - start_y) > 1e-9:
                current.append(('L', start_x, start_y))
            subpaths.append((closed, current))
        current = None
    prev_c = None          # last cubic control, for S
    prev_q = None          # last quadratic control, for T
    command = None

    def number():
        nonlocal i
        if i >= len(tokens) or TOKEN.match(tokens[i]).group(0).isalpha():
            raise PathError('path data ended in the middle of %r' % command)
        value = float(tokens[i])
        i += 1
        return value

    def flag():
        # A flag is one character and may be run together with what follows -
        # "a1 1 0 011 1" is legal and the two flags are the "0" and the "1"
        # inside "011". Handled by taking a digit off the front of the token.
        nonlocal i
        token = tokens[i]
        if token in ('0', '1'):
            i += 1
            return token == '1'
        if token[0] in '01':
            tokens[i] = token[1:]
            return token[0] == '1'
        raise PathError('%r is not a flag' % token)

    while i < len(tokens):
        token = tokens[i]

        if token.isalpha():
            command = token
            i += 1
            if command in 'Zz':
                finish(True)
                x, y = start_x, start_y
                prev_c = prev_q = None
                continue
        elif command is None:
            raise PathError('path data starts with %r, not a command' % token)
        elif command in 'Mm':
            # A repeated moveto argument is an implicit lineto, per the spec.
            command = 'L' if command == 'M' else 'l'

        rel = command.islower()
        upper = command.upper()

        if upper == 'M':
            finish(False)
            px, py = number(), number()
            x, y = (x + px, y + py) if rel else (px, py)
            start_x, start_y = x, y
            current = []
            prev_c = prev_q = None
            continue

        if current is None:
            raise PathError('%r before any moveto' % command)

        if upper == 'L':
            px, py = number(), number()
            x, y = (x + px, y + py) if rel else (px, py)
            current.append(('L', x, y))
            prev_c = prev_q = None
        elif upper == 'H':
            px = number()
            x = x + px if rel else px
            current.append(('L', x, y))
            prev_c = prev_q = None
        elif upper == 'V':
            py = number()
            y = y + py if rel else py
            current.append(('L', x, y))
            prev_c = prev_q = None
        elif upper == 'C':
            a, b, c, d2, e, f = (number() for _ in range(6))
            if rel:
                a, b, c, d2, e, f = x + a, y + b, x + c, y + d2, x + e, y + f
            current.append(('C', a, b, c, d2, e, f))
            prev_c = (c, d2)
            prev_q = None
            x, y = e, f
        elif upper == 'S':
            c, d2, e, f = (number() for _ in range(4))
            if rel:
                c, d2, e, f = x + c, y + d2, x + e, y + f
            a, b = (2 * x - prev_c[0], 2 * y - prev_c[1]) if prev_c else (x, y)
            current.append(('C', a, b, c, d2, e, f))
            prev_c = (c, d2)
            prev_q = None
            x, y = e, f
        elif upper in 'QT':
            if upper == 'Q':
                a, b, e, f = (number() for _ in range(4))
                if rel:
                    a, b, e, f = x + a, y + b, x + e, y + f
            else:
                e, f = number(), number()
                if rel:
                    e, f = x + e, y + f
                a, b = (2 * x - prev_q[0], 2 * y - prev_q[1]) if prev_q else (x, y)
            # Quadratic to cubic, exactly: the two controls sit two thirds of
            # the way from each endpoint to the quadratic's one.
            current.append(('C',
                            x + 2.0 / 3.0 * (a - x), y + 2.0 / 3.0 * (b - y),
                            e + 2.0 / 3.0 * (a - e), f + 2.0 / 3.0 * (b - f),
                            e, f))
            prev_q = (a, b)
            prev_c = None
            x, y = e, f
        elif upper == 'A':
            rx, ry, rot = number(), number(), number()
            large, sweep = flag(), flag()
            e, f = number(), number()
            if rel:
                e, f = x + e, y + f
            for seg in arc_to_cubics(x, y, rx, ry, rot, large, sweep, e, f):
                current.append(('C',) + seg)
            prev_c = prev_q = None
            x, y = e, f
        else:
            raise PathError('%r is not a path command this reads' % command)

    finish(False)

    return subpaths
