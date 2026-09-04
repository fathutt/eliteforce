#!/usr/bin/env python3
"""A .menu file, turned into an RML document and a stylesheet.

The interface is moving to RmlUi, and the screens are moving with it. Doing that
by hand is two comparable sets of work - Jedi Academy's menus and Jedi Outcast's
- and neither of them is interesting: a .menu file is absolute coordinates in a
640x480 space, and absolute positioning in RCSS is the same thing said in a
different vocabulary.

So this is the translator, and it is also the RULER. A screen converted by hand
is a screen somebody has to look at to know whether it still looks right; a
screen converted by a program can be photographed before and after and compared
pixel by pixel, which is what tools/verify/ab_frames.py already does for the
renderer.

WHAT IT REFUSES TO DO SILENTLY. A converter that drops the keywords it does not
know produces a document that looks almost right, and "almost right" in a menu
is a missing button nobody notices until somebody needs it. Every unknown
keyword is reported, and --strict turns the report into a failure.

Usage:
    tools/ui/menu2rml.py IN.menu --out-rml OUT.rml [--out-rcss OUT.rcss]
    tools/ui/menu2rml.py IN.menu --list-unknown
    tools/ui/menu2rml.py --selftest
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

# The virtual screen every .menu file is written in. Not a guess: menuDef rects
# in this game are 0 0 640 480 and the engine maps that onto the window.
SCREEN_W = 640
SCREEN_H = 480


# --------------------------------------------------------------------------
# The tokeniser.
#
# The format is braces, bare words, quoted strings and comments. It is NOT
# newline sensitive - the engine's parser takes one token at a time and does not
# care where the lines are - so this does the same rather than reading lines,
# because a value split across two lines is legal and appears in real files.
# --------------------------------------------------------------------------

TOKEN = re.compile(
    r'''
    //[^\n]*            |   # line comment
    /\*.*?\*/           |   # block comment
    "(?:[^"\\]|\\.)*"   |   # quoted string
    [{}]                |   # braces
    [^\s{}"]+               # bare word
    ''',
    re.VERBOSE | re.DOTALL,
)


def tokenize(text: str) -> list[str]:
    out = []
    for match in TOKEN.finditer(text):
        token = match.group(0)
        if token.startswith("//") or token.startswith("/*"):
            continue
        out.append(token)
    return out


def unquote(token: str) -> str:
    if len(token) >= 2 and token[0] == '"' and token[-1] == '"':
        return token[1:-1]
    return token


# --------------------------------------------------------------------------
# The parse tree: blocks with a name, a list of (key, values) and children.
# --------------------------------------------------------------------------

class Block:
    def __init__(self, kind: str):
        self.kind = kind
        self.props: list[tuple[str, list[str]]] = []
        self.children: list["Block"] = []

    def get(self, key: str, default=None):
        for name, values in self.props:
            if name == key:
                return values
        return default


# Keywords that introduce a nested block. Everything else in a block is a
# property, and a property runs to the next keyword - which is why the set of
# keywords has to be known rather than guessed at.
BLOCK_KEYWORDS = {"menuDef", "itemDef"}

# How many values each property takes. A property whose arity is not here is
# taken to run to the end of its line, which is right for the ones this
# converter has met and is the reason --list-unknown exists.
ARITY = {
    "name": 1, "text": 1, "group": 1, "background": 1, "style": 1,
    "rect": 4, "backcolor": 4, "forecolor": 4, "bordercolor": 4,
    "visible": 1, "fullScreen": 1, "decoration": 0, "border": 1,
    "borderSize": 1, "textscale": 1, "textstyle": 1, "textalign": 1,
    "textalignx": 1, "textaligny": 1, "font": 1, "type": 1, "cvar": 1,
    "action": 1, "mouseEnter": 1, "mouseExit": 1, "onOpen": 1, "onClose": 1,
    "outlinecolor": 4, "descText": 1, "ownerdraw": 1, "cvarTest": 1,
    "showCvar": 1, "hideCvar": 1, "focusSound": 1, "appearance_slot": 1,
}


def parse(tokens: list[str]) -> list[Block]:
    """The outermost braces of a .menu file wrap the whole thing; inside are
    menuDef blocks."""
    pos = 0
    menus: list[Block] = []

    def parse_block(kind: str, start: int) -> tuple[Block, int]:
        block = Block(kind)
        i = start

        if i >= len(tokens) or tokens[i] != "{":
            raise SystemExit("expected { after %s" % kind)
        i += 1

        while i < len(tokens) and tokens[i] != "}":
            word = tokens[i]

            if word in BLOCK_KEYWORDS:
                child, i = parse_block(word, i + 1)
                block.children.append(child)
                continue

            count = ARITY.get(word)
            i += 1

            if count is None:
                # Unknown: take values until the next token that could be a
                # keyword we know, or a brace. Greedy would swallow the rest of
                # the block, so this stops at the first thing that looks like a
                # property name.
                values = []
                while i < len(tokens) and tokens[i] not in ("{", "}") \
                        and tokens[i] not in ARITY and tokens[i] not in BLOCK_KEYWORDS:
                    values.append(tokens[i])
                    i += 1
                block.props.append((word, values))
                continue

            values = tokens[i:i + count]
            i += count
            block.props.append((word, values))

        return block, i + 1

    while pos < len(tokens):
        if tokens[pos] == "{":
            # The file's outer brace. Everything inside is menuDefs.
            pos += 1
            continue
        if tokens[pos] == "}":
            pos += 1
            continue
        if tokens[pos] == "menuDef":
            menu, pos = parse_block("menuDef", pos + 1)
            menus.append(menu)
            continue
        pos += 1

    return menus


# --------------------------------------------------------------------------
# The translation.
# --------------------------------------------------------------------------

def colour(values: list[str]) -> str:
    """0..1 floats to #rrggbbaa, TRUNCATED, because that is what the engine does.

    RB_SetColor is four lines of "backEnd.color2D[i] = cmd->color[i] * 255",
    which in C is a truncation. Rounding here would be nicer arithmetic and the
    wrong answer: 0.1 becomes 25 in the engine and 26 if rounded, and the whole
    point of this converter is that the new screen and the old one are the same
    picture.

    That one step is why the selftest below checks the number rather than
    leaving it to the bench. A frame comparison counts a pixel as changed when a
    channel moves by forty, so it calls a picture that is one step out the same
    picture - measured, not assumed. A shade nobody would notice by eye is a
    shade no pixel comparison worth using for geometry notices either, and it
    has to be caught here or not at all."""
    parts = []
    for value in (values + ["1", "1", "1", "1"])[:4]:
        try:
            f = float(value)
        except ValueError:
            f = 1.0
        parts.append(max(0, min(255, int(f * 255.0))))
    return "#%02x%02x%02x%02x" % tuple(parts)


def rect_rules(values: list[str]) -> list[str]:
    if len(values) < 4:
        return []
    try:
        x, y, w, h = (float(v) for v in values[:4])
    except ValueError:
        return []
    return [
        "position: absolute",
        # dp and not px, and the difference only shows when r_uiScale is not 1.
        # px is a unit of the CONTEXT, which is the window's shape and shrinks
        # as the interface is magnified; dp is a unit of the 480-tall design
        # space every screen in this tree is written in. A .menu file is 640x480
        # by definition, so its numbers are dp.
        "left: %gdp" % x,
        "top: %gdp" % y,
        "width: %gdp" % w,
        "height: %gdp" % h,
    ]


def item_rules(block: Block, unknown: list[str]) -> list[str]:
    rules: list[str] = []

    rect = block.get("rect")
    if rect:
        rules += rect_rules(rect)

    style = block.get("style")
    filled = style and style[0].upper().endswith("FILLED")

    back = block.get("backcolor")
    if back and filled:
        rules.append("background-color: %s" % colour(back))
    elif back:
        # A backcolor without WINDOW_STYLE_FILLED paints nothing in the engine,
        # and it is worth not painting it here either: the fixture's own menu
        # carries a note about a screen that looked collapsed because of exactly
        # this, and a converter that "helpfully" filled it would move the bug
        # rather than carry it across.
        pass

    fore = block.get("forecolor")
    if fore:
        rules.append("color: %s" % colour(fore))

    background = block.get("background")
    if background:
        rules.append("decorator: image(%s)" % unquote(background[0]))

    visible = block.get("visible")
    if visible and visible[0] == "0":
        rules.append("display: none")

    for key, _ in block.props:
        if key not in ARITY:
            unknown.append(key)

    return rules


def convert(menu: Block, unknown: list[str]) -> tuple[str, str]:
    name = unquote((menu.get("name") or ["menu"])[0])

    css: list[str] = []

    # The menu's own rect is 0 0 640 480 in every file that has one, so its
    # rules already carry the screen size; the pair below is for the files that
    # leave it out. Written after, so an explicit rect wins.
    body_rules = item_rules(menu, unknown)
    if not menu.get("rect"):
        body_rules = ["width: %ddp" % SCREEN_W, "height: %ddp" % SCREEN_H] + body_rules

    # AND CENTRED, which it did not have to be while the interface was a 4:3
    # picture and 640 units WAS the whole of it.
    #
    # It is not any more: the context is the window's shape - 853 units wide on
    # a 16:9 screen - and a 640-wide body pinned at zero sits against the left
    # edge with the rest of the monitor beside it. Measured the day the space
    # changed: every element of a converted menu was 160 pixels left of the
    # menu it was converted from, and the lane that compares the two said so.
    body_rules = body_rules + ["left: 50%", "margin-left: -%ddp" % (SCREEN_W // 2)]

    # The body is given the screen's size explicitly. Without it every "right"
    # and "bottom" in the document resolves against a containing block of no
    # width - which does not fail, it puts the element somewhere else, and it
    # reads as the 2D mapping being wrong rather than as a missing rule.
    css.append("body\n{\n\t%s;\n}\n" % ";\n\t".join(body_rules))

    html: list[str] = []
    used: dict[str, int] = {}

    for index, item in enumerate(menu.children):
        item_name = unquote((item.get("name") or ["item%d" % index])[0])
        item_id = re.sub(r"[^A-Za-z0-9_-]", "_", item_name)

        # Two items with one name is legal in a .menu and not in a document.
        seen = used.get(item_id, 0)
        used[item_id] = seen + 1
        if seen:
            item_id = "%s_%d" % (item_id, seen)

        rules = item_rules(item, unknown)
        if rules:
            css.append("div#%s\n{\n\t%s;\n}\n" % (item_id, ";\n\t".join(rules)))

        text = item.get("text")
        inner = unquote(text[0]) if text else ""
        html.append('\t\t<div id="%s">%s</div>' % (item_id, inner))

    rml = (
        "<rml>\n"
        "<head>\n"
        '\t<title>%s</title>\n'
        '\t<link type="text/rcss" href="%s.rcss"/>\n'
        "</head>\n"
        "<body>\n"
        "%s\n"
        "</body>\n"
        "</rml>\n"
    ) % (name, name, "\n".join(html))

    return rml, "\n".join(css)


# --------------------------------------------------------------------------

SELFTEST_MENU = """
{
menuDef
{
    name        "mainMenu"
    fullScreen  1
    rect        0 0 640 480
    visible     1
    style       WINDOW_STYLE_FILLED
    backcolor   0.2 0.2 0.6 1

    itemDef
    {
        name        smokebox
        rect        64 64 512 352
        background  "df3/smoke"
        style       WINDOW_STYLE_FILLED
        backcolor   1 0.3 0.1 1
        forecolor   1 1 1 1
        visible     1
        decoration
    }
}
}
"""


def selftest() -> int:
    menus = parse(tokenize(SELFTEST_MENU))

    if len(menus) != 1:
        print("selftest: parsed %d menus, wanted 1" % len(menus), file=sys.stderr)
        return 1

    unknown: list[str] = []
    rml, rcss = convert(menus[0], unknown)

    checks = [
        ("the menu keeps its name", "<title>mainMenu</title>" in rml),
        ("the item becomes a div", 'id="smokebox"' in rml),
        ("the body carries the screen size", "width: 640dp" in rcss),
        ("and is centred in a window that is wider", "margin-left: -320dp" in rcss),
        ("the menu's fill is the colour it says", "background-color: #333399ff" in rcss),
        # 0.1 is the case that tells the two conversions apart: the engine
        # truncates 25.5 to 25 and rounding would give 26. Nobody would see the
        # difference and every pixel comparison would.
        ("a colour truncates the way the engine does", "background-color: #ff4c19ff" in rcss),
        ("the item keeps its rectangle", "left: 64dp" in rcss and "width: 512dp" in rcss),
        ("the background becomes a decorator", "decorator: image(df3/smoke)" in rcss),
        ("nothing was left unrecognised", not unknown),
    ]

    failed = 0
    for what, ok in checks:
        print("  %-42s %s" % (what, "ok" if ok else "FAIL"))
        if not ok:
            failed += 1

    if failed:
        print("\n--- rml ---\n%s\n--- rcss ---\n%s" % (rml, rcss), file=sys.stderr)
        return 1

    print("menu2rml: %d check(s) passed" % len(checks))
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("source", nargs="?", help="the .menu file")
    ap.add_argument("--out-rml")
    ap.add_argument("--out-rcss")
    ap.add_argument("--menu", help="which menuDef, when the file has several")
    ap.add_argument("--list-unknown", action="store_true",
                    help="report the keywords this converter does not understand")
    ap.add_argument("--strict", action="store_true",
                    help="fail if anything was left unrecognised")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args()

    if args.selftest:
        return selftest()

    if not args.source:
        ap.error("a .menu file, or --selftest")

    menus = parse(tokenize(Path(args.source).read_text(errors="replace")))

    if not menus:
        print("%s: no menuDef in it" % args.source, file=sys.stderr)
        return 1

    chosen = menus[0]
    if args.menu:
        for menu in menus:
            if unquote((menu.get("name") or [""])[0]) == args.menu:
                chosen = menu
                break
        else:
            print("%s: no menu called %s" % (args.source, args.menu), file=sys.stderr)
            return 1

    unknown: list[str] = []
    rml, rcss = convert(chosen, unknown)

    if unknown or args.list_unknown:
        counted: dict[str, int] = {}
        for key in unknown:
            counted[key] = counted.get(key, 0) + 1
        for key in sorted(counted):
            print("not understood: %s x%d" % (key, counted[key]), file=sys.stderr)

    if args.out_rml:
        Path(args.out_rml).write_text(rml)
    if args.out_rcss:
        Path(args.out_rcss).write_text(rcss)
    if not args.out_rml and not args.out_rcss:
        print(rml)
        print(rcss)

    if unknown and args.strict:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
