#!/usr/bin/env python3
"""Every setting this engine registers, what kind it is, and whether it is real.

Written for the settings screen. A screen is drawn from a list, and the list
that existed was fourteen rows long - the ones somebody had got round to - while
the engine registers four hundred and seventy cvars. Nobody could say which of
those a person should ever see, which are diagnostics, which are cheats, and
which are names left over from an OpenGL engine of 1999 with nothing behind
them.

So this enumerates all of them and sorts them into the four groups a player
recognises - video, audio, controls, gameplay - plus the ones that are nobody's
business but ours. It also carries over the reachability answer from
cvar_reach.py, because a row offering a setting that nothing reads is the same
defect as the setting itself, one layer up and harder to see.

What it is NOT: a claim that a setting works. "Read" means the value reaches
code, not that the code does anything worth doing. That question belongs to the
bench, one lane at a time.

    python3 tools/audit/cvar_inventory.py            the table
    python3 tools/audit/cvar_inventory.py --markdown for pasting into a document
    python3 tools/audit/cvar_inventory.py --selftest the checks on the checker
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)

import cvar_reach

TABLE = os.path.join(ROOT, "src", "render", "vulkan", "tr_init.cpp")

# The renderer's registration table, with its description column. cvar_reach's
# ENTRY stops at the flags because reachability does not care what a setting is
# for; this does.
TABLE_ENTRY = re.compile(
    r'\{\s*&(\w+)\s*,\s*"([^"]+)"\s*,\s*"([^"]*)"\s*,\s*([^,]+),\s*'
    r'((?:"(?:[^"\\]|\\.)*"\s*)+)', re.S)

# Every form a registration takes in this tree. Four of them, because the engine,
# the two game modules and the old interface each reach the cvar system by a
# different name for the same thing.
REGISTER = re.compile(
    r'(?:Cvar_Get|gi\.cvar|cgi_Cvar_Get|trap_Cvar_Get|ui\.Cvar_Create|Cvar_Create)'
    r'\s*\(\s*"([^"]+)"\s*,\s*"([^"]*)"\s*,\s*([A-Za-z_0-9| \t]+)\s*'
    # The fourth argument is the description, and it is optional in two
    # different ways: an older call has none at all, and a call that has
    # nothing useful to say passes NULL. Both have to match, or the setting
    # falls out of the inventory altogether - which is what happened the first
    # time this ran after the game side gained the parameter: thirty-six
    # settings vanished from a document whose whole job is to list them.
    r'(?:,\s*(?:NULL|nullptr|((?:"(?:[^"\\]|\\.)*"\s*)+)))?\s*\)', re.S)

# What a setting DOES, in the words already beside it.
#
# Cvar_Get takes a description and the renderer's table has a column for one.
# Eighty-one of two hundred and twenty-two renderer settings use it and the rest
# do not, so this reports what is there and counts what is not - which is the
# only honest thing it can do. Inventing a description from a name would produce
# four hundred plausible sentences, some of them wrong, and a wrong description
# is worse than none: none sends a person to the code.
STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')


def joined(literal):
    """Adjacent C string literals, as one string."""
    if not literal:
        return ""
    text = "".join(STRING.findall(literal)).replace('\\"', '"')

    # A description is one cell of a table here, and several of them carry
    # embedded newlines and tabs from a time when they were printed to a
    # console. Flattened rather than dropped: the words are still the words.
    text = text.replace("\\n", " ").replace("\\t", " ")
    return " ".join(text.split())

# Which group a setting belongs to, by prefix. The prefixes are not decoration:
# this engine's naming has been consistent since Quake, and where it is not, the
# override table below says so by name.
#
# "system" is the fifth group and the honest one: a player never sees a file
# system path, a network setting or a developer's counter, and pretending those
# belong in one of the four would be worse than admitting there is a fifth.
BY_PREFIX = [
    ("video",    ("r_", "vk_", "vid_")),
    ("audio",    ("s_", "snd_", "music_", "sound_")),
    ("controls", ("in_", "m_", "j_", "joy_", "k_")),
    ("gameplay", ("g_", "cg_", "npc_", "saber", "broadsword_", "pmove_",
                  "ui_", "d_", "bg_")),
    ("system",   ("com_", "fs_", "sv_", "net_", "cm_", "con_", "se_", "sp_",
                  "cl_", "timescale", "developer", "logfile", "journal")),
]

# Where the prefix lies, or where there is no prefix at all. Each of these was
# looked at rather than guessed.
OVERRIDE = {
    # Movement and looking. cl_ is the client, and most of the client is system,
    # but these six are the mouse and the keyboard.
    "cl_run":              "controls",
    "cl_freelook":         "controls",
    "cl_mouseAccel":       "controls",
    "cl_pitchspeed":       "controls",
    "cl_yawspeed":         "controls",
    "cl_anglespeedkey":    "controls",
    "sensitivity":         "controls",
    "cl_bypassMouseInput": "controls",

    # Sound, without the prefix.
    "s_initsound":         "audio",
    "s_language":          "system",

    # The interface's own scale and framing are video, whatever they start with.
    "cl_hudLayout":        "video",
    "cl_inspector":        "system",
    "cl_rmlMenu":          "system",
    "cl_rmlEscape":        "system",
    "cl_rmlTest":          "system",

    # Language selection is not audio and not gameplay; it is the shape of the
    # whole product, and it has its own screen everywhere it exists.
    "se_language":         "language",
    "sp_language":         "language",

    # No prefix at all, because they predate the convention. Each was read.
    "sex":                 "gameplay",     # which player model, not a setting
    "snd":                 "gameplay",     # the player's voice set
    "handicap":            "gameplay",
    "broadsword":          "gameplay",
    "debug_subdivision":   "gameplay",
    "devMode":           "gameplay",
    "spawntarget":         "state",
    "mapname":             "state",
    "nextmap":             "state",
    "activeAction":        "state",
    "skippingCinematic":   "state",
    "newTotalSecrets":     "state",
    "tier_storyinfo":      "state",
    "tiers_complete":      "state",
    "fixedtime":           "system",
    "sys_lowmem":          "system",
    "snaps":               "system",
    "showdrop":            "system",
    "showpackets":         "system",
    "speedslog":           "system",
    "scr_conspeed":        "system",
    "pano":                "video",        # panorama capture
    "panoNumShots":        "video",
    "debuggraph":          "system",
    "timegraph":           "system",
    "graphheight":         "system",
    "graphscale":          "system",
    "graphshift":          "system",

    # ui_ is the old interface's mirror of other people's cvars - ui_r_picmip
    # and friends - not settings in their own right.
    # (handled by the ui_ prefix above, which lands them in gameplay; the
    #  mirrors are stripped separately below.)
}

# The old interface keeps a shadow copy of a dozen renderer settings, named
# ui_r_something, so that a menu can edit them and apply on exit. They are not
# settings; they are a mechanism, and it goes away with the old menu.
MIRROR = re.compile(r'^ui_(r_|cg_|s_)')


def classify(name):
    if name in OVERRIDE:
        return OVERRIDE[name]
    lowered = name.lower()
    for group, prefixes in BY_PREFIX:
        for prefix in prefixes:
            if lowered.startswith(prefix.lower()):
                return group
    return "unsorted"


def scope_of(where):
    """Map a relative source path to a deterministic registration scope label."""
    norm = where.replace("\\", "/")
    if norm.startswith("src/game/ja/"):
        return "ja"
    if norm.startswith("src/game/jo/"):
        return "jo"
    if norm.startswith("src/game/"):
        return "game"
    if norm.startswith("src/render/"):
        return "render"
    return "engine"


def keep(found, name, entry):
    """Record every registration so multi-game and multi-layer cvars stay order-independent."""
    found.setdefault(name, []).append(entry)


def merge_registrations(entries):
    """Deterministically collapse registrations of one cvar without depending on walk order.

    Entries are (default, flags, where, desc). Identical defaults collapse into one;
    differing defaults across scopes (e.g. ja vs jo) are formatted as
    'ja: <val> / jo: <val>' in sorted scope order. Flags are unioned across scopes
    (sorted tokens) and the first non-empty description in deterministic order wins.
    """
    ordered = sorted(entries, key=lambda e: (scope_of(e[2]), e[2].replace("\\", "/"), e[0], e[1]))
    # Pick one canonical representative per scope (prefer one carrying a description).
    by_scope = {}
    for default, flags, where, desc in ordered:
        sc = scope_of(where)
        prev = by_scope.get(sc)
        if prev is None or (not prev[3] and desc):
            by_scope[sc] = (default, flags, where, desc)

    scopes = sorted(by_scope.keys())
    distinct_defaults = {by_scope[s][0] for s in scopes}
    if len(distinct_defaults) <= 1:
        default = by_scope[scopes[0]][0]
    else:
        default = " / ".join("%s: %s" % (s, by_scope[s][0] or '""') for s in scopes)

    flag_tokens = []
    seen_flags = set()
    for s in scopes:
        for tok in by_scope[s][1].replace("|", " ").split():
            if tok and tok not in seen_flags:
                seen_flags.add(tok)
                flag_tokens.append(tok)
    flags = " | ".join(flag_tokens) if flag_tokens else "0"

    desc = ""
    for s in scopes:
        if by_scope[s][3]:
            desc = by_scope[s][3]
            break
    where = ", ".join(by_scope[s][2] for s in scopes)
    return (default, flags, where, desc)


def collect():
    """name -> (default, flags, where, desc), deterministically merged across scopes."""
    raw_found = {}

    for path in cvar_reach.sources():
        raw = cvar_reach.strip_comments(
            open(path, encoding="utf-8", errors="replace").read())
        for match in REGISTER.finditer(raw):
            entry = (match.group(2), " ".join(match.group(3).split()),
                     os.path.relpath(path, ROOT), joined(match.group(4)))
            keep(raw_found, match.group(1), entry)

    # And the renderer's own table, which is a table rather than four hundred
    # calls and so matches none of the patterns above.
    table_text = open(TABLE, encoding="utf-8", errors="replace").read()
    for match in TABLE_ENTRY.finditer(table_text):
        keep(raw_found, match.group(2),
             (match.group(3), " ".join(match.group(4).split()),
              os.path.relpath(TABLE, ROOT), joined(match.group(5))))

    return {name: merge_registrations(entries) for name, entries in raw_found.items()}


def unread_names():
    """The names cvar_reach.py says nothing looks at."""
    table_text = open(TABLE, encoding="utf-8", errors="replace").read()
    entries = cvar_reach.ENTRY.findall(table_text)
    variables = {var for var, _n, _d, _f in entries}
    uses = {var: 0 for var in variables}
    names = set()

    for path in cvar_reach.sources():
        raw = cvar_reach.strip_comments(
            open(path, encoding="utf-8", errors="replace").read())
        text = cvar_reach.strip_strings(raw)

        for hit in cvar_reach.BY_NAME.finditer(raw):
            names.add(hit.group(1))

        for var in variables:
            found = len(re.findall(r'\b%s\b' % re.escape(var), text))
            if not found:
                continue
            if path == TABLE:
                found -= 2
            elif path.endswith("tr_local.h") or path.endswith("vk_local.h"):
                found -= 1
            if found > 0:
                uses[var] += found

    return {name for var, name, _d, _f in entries
            if uses[var] == 0 and name not in names}


# "state" is a sixth group and not a settings group at all: a cvar the engine
# uses to carry a value from one place to another - the current map's name, how
# many secrets the level had - which a person must never see on a screen. They
# are cvars because that is the only global this engine has, not because they
# are settings.
ORDER = ("video", "audio", "controls", "gameplay", "language", "system",
         "state", "unsorted")

# Inside a group, what the setting is ABOUT. Matched in order against the name,
# first hit wins, so the specific patterns come before the general ones.
#
# This exists because a group of two hundred rows is not a group. "Video" is
# where a person goes to change the resolution and also where twenty-three
# debug views live, and putting those on one screen is how a settings screen
# ends up being avoided rather than used.
#
# The last entry of each list is a catch-all, and it is deliberately named
# "other" rather than left blank: a growing "other" is the signal that a
# subgroup is missing, and a blank one says nothing.
SUBGROUPS = {
    "video": [
        ("display",     ("mode", "fullscreen", "customwidth", "customheight",
                         "swapinterval", "gamma", "displayrefresh", "noborder",
                         "centerwindow", "renderscale", "renderwidth",
                         "renderheight", "presentbits", "aspect", "hudlayout",
                         "ignorehwgamma", "allowsoftwaregl", "stereo")),
        ("lighting",    ("shadow", "dlight", "light", "tonemap", "exposure",
                         "hdr", "bloom", "glow", "overbright", "ambient",
                         "directed", "cubemap", "ibl", "sun", "greyscale")),
        ("textures",    ("picmip", "texturebits", "texturemode", "ext_compress",
                         "ext_texture", "ext_max_aniso", "detailtextures",
                         "simplemipmaps", "colormiplevels", "roundimagesdown",
                         "intensity", "nomip", "defaultimage", "ext_preferred",
                         "ext_gamma", "ext_multitexture", "ext_compiled")),
        ("materials",   ("normalmap", "specular", "parallax", "basenormal",
                         "basespecular", "baseparallax", "gennormal",
                         "weldmodelnormals", "environmentmapping", "refraction",
                         "singleshader", "printshaders", "neatsky", "skycubemap")),
        ("geometry",    ("subdivisions", "lodbias", "lodscale", "lodcurveerror",
                         "vbo", "patchstitching", "znear", "zfar", "nocurves",
                         "vertexlight", "prepass", "depthprepass")),
        ("effects",     ("softparticle", "surfacesprite", "liquid", "water",
                         "weather", "fog", "flares", "marks", "anamorphic",
                         "ssao", "smaa", "motionblur", "dof")),
        ("performance", ("finish", "uploadqueue", "smp", "speeds", "primitives",
                         "ext_supersample", "ext_multisample", "ext_alpha",
                         "maxpolys", "maxpolyverts", "dynamiclight")),
        ("diagnostics", ("debug", "show", "no", "log", "measure", "ignore",
                         "skipbackend", "clear", "portal", "lockpvs", "flush",
                         "capture", "avi", "screenshot", "verbose", "singlemap")),
        ("other",       ()),
    ],
    "audio": [
        ("output",      ("initsound", "khz", "mixahead", "mixprestep", "device",
                         "bits", "channels", "openal", "doppler")),
        ("volume",      ("volume", "musicvolume", "ambientvolume")),
        ("music",       ("music", "dms")),
        ("voice",       ("voice", "language", "subtitle", "lipsync")),
        ("diagnostics", ("show", "debug", "test", "info")),
        ("other",       ()),
    ],
    "controls": [
        ("mouse",       ("sensitivity", "m_", "mouse", "freelook")),
        ("movement",    ("run", "anglespeed", "pitchspeed", "yawspeed")),
        ("devices",     ("in_", "joy", "j_", "k_")),
        ("other",       ()),
    ],
    "gameplay": [
        ("combat",      ("saber", "dismember", "weapon", "damage", "gore",
                         "force", "blood", "knockdown")),
        ("player",      ("speed", "gravity", "jump", "stamina", "health",
                         "char_", "player", "thirdperson", "fov")),
        ("npc",         ("npc", "ai", "corpse", "spawn", "team")),
        ("hud",         ("hud", "crosshair", "draw", "marks", "subtitle",
                         "hudfiles", "screen")),
        ("difficulty",  ("skill", "difficulty", "cheat", "god")),
        ("diagnostics", ("debug", "show", "d_", "broadsword", "icarus",
                         "developer", "log", "timers", "stats")),
        ("other",       ()),
    ],
    "system": [
        ("files",       ("fs_", "pak", "basepath", "homepath", "cdpath", "game")),
        ("memory",      ("hunk", "zone", "megs", "affinity")),
        ("logging",     ("logfile", "journal", "developer", "timestamps",
                         "printf", "ansicolor", "speeds")),
        ("network",     ("net_", "sv_", "cl_time", "cl_connect", "cl_packet",
                         "cl_max", "cl_no", "rate", "snaps")),
        ("interface",   ("cl_rml", "cl_inspector", "con_", "ui_")),
        ("timing",      ("timescale", "fixedtime", "maxfps", "busywait",
                         "frame", "com_time")),
        ("other",       ()),
    ],
}


# Where a keyword lands the setting in the wrong place. Each of these was read
# rather than guessed, and the list is short on purpose: a long one means the
# keywords are wrong and should be fixed instead.
SUB_OVERRIDE = {
    "r_modelpoolmegs":     "performance",
    "r_ext_texture_env_add": "textures",
    "r_uifullscreen":      "other",
    "r_availableModes":    "display",
    "cl_hudLayout":        "display",
}


def subgroup(group, name):
    if name in SUB_OVERRIDE:
        return SUB_OVERRIDE[name]
    lowered = name.lower()
    for label, patterns in SUBGROUPS.get(group, []):
        if not patterns:
            return label
        for pattern in patterns:
            if pattern in lowered:
                return label
    return "other"


def main():
    if "--selftest" in sys.argv:
        return selftest()

    markdown = "--markdown" in sys.argv

    found = collect()
    unread = unread_names()

    groups = {}
    mirrors = 0
    described = 0
    for name, entry in sorted(found.items(), key=lambda x: x[0].lower()):
        default, flags, where = entry[0], entry[1], entry[2]
        desc = entry[3] if len(entry) > 3 else ""
        if MIRROR.match(name):
            mirrors += 1
            continue
        if desc:
            described += 1
        groups.setdefault(classify(name), []).append((name, default, flags, desc))

    total = sum(len(v) for v in groups.values())
    if markdown:
        print("# Every setting this engine registers")
        print()
        print("Generated by `tools/audit/cvar_inventory.py`. **Do not edit by")
        print("hand** - regenerate it.")
        print()
        print("**%d settings**, of which %d are the old interface's shadow copies."
              % (total, mirrors))
        print()
        print("**%d of them say what they do** - Cvar_Get takes a description and"
              % described)
        print("the renderer's table has a column for one. The rest are blank in the")
        print("code, and are blank here: a description invented from a name would be")
        print("four hundred plausible sentences, some of them wrong, and a wrong one")
        print("is worse than none - none at least sends you to the code.")
        print()
        print("`NOTHING READS IT` means there is nothing behind the name: the")
        print("engine registers it and never looks at it again.")
    else:
        print("%d setting(s), plus %d shadow copies the old interface keeps"
              % (total, mirrors))
    print()

    for group in ORDER:
        rows = groups.get(group)
        if not rows:
            continue

        shown = [r for r in rows if "CVAR_CHEAT" not in r[2]]
        cheats = len(rows) - len(shown)

        if markdown:
            print("## %s - %d" % (group, len(rows)))
            if cheats:
                print()
                print("*%d of them are cheats and belong on no screen.*" % cheats)
        else:
            print("%s - %d setting(s)%s" % (
                group, len(rows), ", %d of them cheats" % cheats if cheats else ""))

        buckets = {}
        for row in rows:
            buckets.setdefault(subgroup(group, row[0]), []).append(row)

        labels = [label for label, _p in SUBGROUPS.get(group, [])] or ["other"]

        for label in labels:
            bucket = buckets.get(label)
            if not bucket:
                continue
            print()
            if markdown:
                print("### %s (%d)" % (label, len(bucket)))
                print()
                print("| setting | default | applies | what it does | |")
                print("|---|---|---|---|---|")
            else:
                print("  %s (%d)" % (label, len(bucket)))
            emit(bucket, unread, markdown)

        print()

    return 0


def emit(rows, unread, markdown):
        for name, default, flags, desc in rows:
            note = []
            if "CVAR_CHEAT" in flags:
                note.append("cheat")
            if "CVAR_LATCH" in flags:
                note.append("needs vid_restart")
            if name in unread:
                note.append("**NOTHING READS IT**")
            if "CVAR_ARCHIVE" in flags:
                note.append("saved")

            if markdown:
                print("| `%s` | `%s` | %s | %s | %s |" % (
                    name, default or '""',
                    "restart" if "CVAR_LATCH" in flags else "at once",
                    desc.replace("|", "\\|") if desc else "",
                    " ".join(note)))
            else:
                print("    %-30s %-10s %s" % (name, default or '""', ", ".join(note)))
                if desc:
                    print("        %s" % desc)


SELFTEST = [
    ("r_picmip",     "video"),
    ("s_volume",     "audio"),
    ("sensitivity",  "controls"),
    ("in_mouse",     "controls"),
    ("g_speed",      "gameplay"),
    ("cg_fov",       "gameplay"),
    ("com_hunkMegs", "system"),
    ("se_language",  "language"),
    ("cl_run",       "controls"),
    ("cl_timeout",   "system"),
]


def selftest():
    bad = 0

    for name, wanted in SELFTEST:
        got = classify(name)
        if got != wanted:
            print("selftest: %s sorted as %s, wanted %s" % (name, got, wanted))
            bad += 1

    for name in ("ui_r_picmip", "ui_cg_shadows"):
        if not MIRROR.match(name):
            print("selftest: %s is a shadow copy and was not recognised" % name)
            bad += 1

    # And a real registration is found by the pattern. Without this the tool
    # answers "nothing is registered anywhere" and prints a tidy empty table.
    # All three shapes a registration takes, because a regex that stops
    # matching one of them does not fail - it quietly drops those settings out
    # of the inventory. That happened: the game side gained a fourth argument
    # and thirty-six settings left the document without a word.
    shapes = [
        ('cl_run = Cvar_Get( "cl_run", "1", CVAR_ARCHIVE );', ""),
        ('gi.cvar( "g_speed", "250", CVAR_ARCHIVE, NULL );', ""),
        ('gi.cvar( "g_gravity", "800", CVAR_ARCHIVE, "world gravity" );',
         "world gravity"),
    ]

    for source, wanted in shapes:
        match = REGISTER.search(source)
        if not match:
            print("selftest: this registration was not recognised: %s" % source)
            bad += 1
            continue
        got = joined(match.group(4))
        if got != wanted:
            print("selftest: %s gave the description %r, wanted %r"
                  % (source, got, wanted))
            bad += 1

    # CI-39: multi-game duplicate registrations must merge deterministically
    # regardless of filesystem walk order, preserving distinct per-game defaults.
    ja_entry = ("yellow", "CVAR_ARCHIVE", "src/game/" + "ja/sim/g_game_hooks.h", "saber blade colour")
    jo_entry = ("blue", "CVAR_ARCHIVE", "src/game/" + "jo/sim/g_game_hooks.h", "")
    fwd = merge_registrations([ja_entry, jo_entry])
    rev = merge_registrations([jo_entry, ja_entry])
    if fwd != rev:
        print("selftest: merge_registrations depended on input order: %r vs %r" % (fwd, rev))
        bad += 1
    if fwd[0] != "ja: yellow / jo: blue" or fwd[3] != "saber blade colour":
        print("selftest: unexpected merged multi-game cvar: %r" % (fwd,))
        bad += 1

    if bad:
        print()
        print("%d selftest failure(s)." % bad)
        return 1

    print("selftest: %d case(s), all sorted as intended" % (len(SELFTEST) + 4 + len(shapes)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
