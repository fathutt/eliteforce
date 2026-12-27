#!/usr/bin/env python3
"""A command the bench issued and nothing executed, read off the tree.

WHAT THIS IS FOR, and it is worth stating as a defect rather than as a rule.

smoke_headless.sh drives the engine entirely from +arguments and from cfg files
it writes itself. A name in there that nothing answers is a STEP OF THE LANE
THAT DID NOT HAPPEN - and the lane goes on to judge frames that were never taken
under the conditions it believes it set. That is not a hypothetical: df3_sun.cfg
asked for a camera position with

    setviewpos 0 0 -15 0

as its first line, the engine answered

    execing df3_sun.cfg
    Unknown command "setviewpos"
    ----- R_Init -----

and the lane was GREEN for weeks. Green because setviewpos subtracts 25 for eye
height, so the position it asked for was exactly the spawn point and the yaw it
asked for was exactly the spawn yaw. Nothing moved, and nothing showed it.

WHY IT IS A GATE AND NOT A RUN. The obvious way to find the rest of them is to
run the remaining stages and grep each log. A single lane is 230-540 seconds, so
the eighty or so that were unchecked are more than seven hours - longer than a
session lives. Both shapes of the defect are readable off the tree in a second,
so they are read off the tree.

TWO CHECKS.

  1. THE VOCABULARY. Every token this bench puts in command position is
     registered somewhere in this tree: an engine or renderer command, a cvar, a
     cgame command, a name in the cgame's gcmds[] forwarding list, or a branch
     of the game module's ClientCommand. A token in none of those is a typo, and
     a typo in a cfg is silent.

  2. THE COLD CONFIG. `+exec` that shares a step with `+map` and has no `+wait`
     between them is executed in the SAME pass of the console buffer as the map
     command - the buffer runs straight through to the first wait - which is
     before the client exists. If such a cfg's first cgame or forwarded command
     comes before its own first `wait`, that command is issued into nothing.

WHAT THIS GATE CANNOT SEE, and it prints the size of that rather than implying
it is zero: a command assembled by the shell, where the first word of the line
comes out of a variable. There were none on the day this was written and the
count is printed every run, because "nothing was skipped" is a measurement and
not an assumption.

Usage:
    tools/ci/check_console_vocab.py [root]
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

BENCH = "tools/verify/smoke_headless.sh"

# --------------------------------------------------------------------------
# The dictionary, read off the tree.
# --------------------------------------------------------------------------

# THE SEARCH IS WIDER THAN code/ AND games/, AND THAT IS NOT TIDINESS.
#
# The first version of this file read those two and reported three names that do
# not exist: in_pushkey, in_pushmouse, in_keyboardDebug. All three are real and
# all three live in src/platform/sdl/sdl_input.cpp. A negative result from a narrow
# search is not a fact, and here it would have been three facts in a row.
CODE_DIRS = ("src",)   # REPO-01: was code, shared, games

SKIP = ("third_party/", "lib/", "build")
SUFFIXES = {".cpp", ".c", ".h"}

ADD_COMMAND = re.compile(
    r'\b(?:ri\.|gi\.|cgi_|trap_)?(?:Cmd_)?AddCommand(?:List)?\s*\(\s*"([^"]+)"'
)

# AND THE OTHER HALF OF THE ENGINE'S COMMANDS, which the first version of this
# file did not read and which made it report screenshot_tga as a name nothing
# registers. The renderer does not call Cmd_AddCommand per command; it declares
# a table of { "name", function } and registers the lot in a loop, exactly as
# the cgame does. Eight of the names this bench uses most are in it.
CMD_TABLE = re.compile(r'\{\s*"([^"]+)"\s*,\s*&?\s*[A-Za-z_][A-Za-z0-9_]*\s*\}')

# The engine, the renderer and both games each spell the same registration
# differently. Taken from tools/ci/check_cvars.py, which had to solve the same
# problem for a different question.
CVAR_CALL = re.compile(
    r'(?:gi\.cvar|cgi_Cvar_Get|trap_Cvar_Get|Cvar_Get)\s*\(\s*"([^"]+)"'
    r'|Cvar_Register\s*\(\s*[^,]+,\s*"([^"]+)"'
)

# The cgame and the renderer do not call per setting; they fill a table of
# { &variable, "name", "default", flags } and register the lot in a loop.
CVAR_TABLE = re.compile(
    r'\{\s*(?:&\s*[A-Za-z_][A-Za-z0-9_]*|NULL|nullptr)\s*,\s*"([^"]+)"\s*,\s*'
    r'(?:"[^"]*"|[A-Za-z_][A-Za-z0-9_]*\s*\([^()]*\))\s*,'
)

# The list the cgame registers so that tab completion knows them, and which the
# client then forwards to the server because the cgame answers none of them.
GCMDS_BLOCK = re.compile(
    r'gcmds\s*\[\s*\]\s*=\s*\{(.*?)\}\s*;', re.S
)

# The game module's ClientCommand is one long if/else chain rather than a table.
CLIENT_CMD = re.compile(r'Q_stricmp\s*\(\s*cmd\s*,\s*"([^"]+)"\s*\)')

# AND THE SERVER'S OWN COMMANDS, which are a THREE-column table and therefore
# invisible to the two-column one above: { "name", function, flags }. exitview
# is in it, and it was the single finding of the first version of this gate that
# turned out to be the gate's own hole rather than the bench's. A gate whose
# only finding is its own blind spot is worse than no gate, because the finding
# looks like work.
SVCMD_TABLE = re.compile(
    r'\{\s*"([^"]+)"\s*,\s*&?\s*[A-Za-z_][A-Za-z0-9_]*\s*,\s*[A-Za-z_]'
)

STRING_IN_LIST = re.compile(r'"([^"]+)"')


def sources(root: Path):
    for top in CODE_DIRS:
        base = root / top
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if path.suffix not in SUFFIXES or not path.is_file():
                continue
            rel = path.relative_to(root).as_posix()
            if rel.startswith(SKIP):
                continue
            yield rel, path


def read_vocabulary(root: Path) -> dict:
    """Four sets, because the cold check needs to tell two of them apart."""
    local = set()        # answered without a client: engine, renderer, cvars
    cgame = set()        # answered by the cgame, which does not exist yet
    forwarded = set()    # answered by the server, which does not exist yet

    for rel, path in sources(root):
        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue

        for name in ADD_COMMAND.findall(text):
            local.add(name.lower())
        for m in CVAR_CALL.finditer(text):
            name = m.group(1) or m.group(2)
            if name:
                local.add(name.lower())
        for name in CVAR_TABLE.findall(text):
            local.add(name.lower())
        if "cg_consolecmds" not in rel:
            for name in CMD_TABLE.findall(text):
                local.add(name.lower())

        if "cg_consolecmds" in rel:
            for name in CMD_TABLE.findall(text):
                cgame.add(name.lower())
            for block in GCMDS_BLOCK.findall(text):
                for name in STRING_IN_LIST.findall(block):
                    forwarded.add(name.lower())

        if rel.endswith(("sim/g_cmds.cpp", "sim/g_cmds_ja.cpp", "sim/g_cmds_jo.cpp")):
            for name in CLIENT_CMD.findall(text):
                forwarded.add(name.lower())

        # ARC-89 moved the tables out of g_svcmds.cpp and into a per-game
        # header, and this gate found out the way gates do: it reported
        # "entitylist" as a command nothing registers. The path is now a
        # PROPERTY rather than a name - any file holding a table of this shape -
        # so the next move does not cost another red lane. CI-25's lesson,
        # applied to a second gate.
        if SVCMD_TABLE.search(text):
            for name in SVCMD_TABLE.findall(text):
                forwarded.add(name.lower())

    return {"local": local, "cgame": cgame, "forwarded": forwarded}


# --------------------------------------------------------------------------
# The bench, parsed.
# --------------------------------------------------------------------------

CFG_END = re.compile(r'^\s*\}\s*>\s*"\$RUN/base/([A-Za-z0-9_]+\.cfg)"\s*$')
ECHO = re.compile(r'^\s*echo\s+(.*)$')
ARRAY_START = re.compile(r'^\s*([A-Za-z_][A-Za-z0-9_]*)\+?=\(\s*(.*)$')


def _unquote(rest: str) -> str | None:
    """The argument of an echo, or None when it is not one word we can read."""
    rest = rest.strip()
    if not rest:
        return ""
    if rest[0] == '"':
        end = rest.find('"', 1)
        while end > 0 and rest[end - 1] == "\\":
            end = rest.find('"', end + 1)
        if end < 0:
            return None
        return rest[1:end]
    if rest[0] == "'":
        end = rest.find("'", 1)
        if end < 0:
            return None
        return rest[1:end]
    # Unquoted: the shell splits it, and the first word is still the first word.
    return rest


def parse_cfg_blocks(text: str):
    """Every `{ ... } > "$RUN/base/NAME.cfg"` block, as (name, line, commands).

    THE BLOCKS ARE KEYED BY POSITION AND NOT BY NAME, and that was a defect.
    Keying a dictionary by the cfg's name loses one: df3_ao.cfg is written in
    two mutually exclusive branches. Fifty-five redirections and fifty-four
    names is the whole symptom, and it is the sort that reads as a rounding
    error rather than as a lost block.
    """
    lines = text.split("\n")
    opens = []
    blocks = []

    for i, line in enumerate(lines):
        if line.strip() == "{":
            opens.append(i)
            continue
        m = CFG_END.match(line)
        if not m:
            continue
        if not opens:
            continue
        start = opens.pop()
        commands = []
        for j in range(start + 1, i):
            em = ECHO.match(lines[j])
            if not em:
                continue
            arg = _unquote(em.group(1))
            if arg is None:
                continue
            arg = arg.strip()
            if not arg:
                continue
            commands.append((j + 1, arg))
        blocks.append((m.group(1), start + 1, commands))

    return blocks


def parse_arrays(text: str):
    """Every array literal in the file, as (name, line, tokens).

    A STEP LIST ENDS WITH A BRACKET, NOT WITH A NEWLINE. The first version read
    one physical line at a time and saw `+map df3_limbs` at the end of a line as
    a map with nothing after it - which is exactly the shape this file is
    looking for, so it found it everywhere and meant nothing. The step lists
    here are written across two and three lines.
    """
    lines = text.split("\n")
    arrays = []
    i = 0
    while i < len(lines):
        m = ARRAY_START.match(lines[i])
        if not m:
            i += 1
            continue

        name = m.group(1)
        start = i
        buf = m.group(2)
        depth = 1 - buf.count(")") + buf.count("(")
        collected = [buf]
        while depth > 0 and i + 1 < len(lines):
            i += 1
            piece = lines[i]
            # A comment inside an array literal is still a comment.
            if piece.lstrip().startswith("#"):
                continue
            depth += piece.count("(") - piece.count(")")
            collected.append(piece)

        joined = " ".join(collected)
        joined = joined[: joined.rfind(")")] if ")" in joined else joined
        arrays.append((name, start + 1, joined.split()))
        i += 1

    return arrays


DOLLAR = re.compile(r'[$`"\']')

# THE SECOND WORD OF THESE IS A CVAR NAME, and checking only the first word
# would leave most of the bench unchecked. `set r_fastsky 1` puts "set" in
# command position - which is always registered - and the name that can be a
# typo is the one after it. A bare `r_ambientScale 0` in a config is checked by
# the ordinary rule; `set r_ambientScale 0` has to be checked by this one, or
# the same defect is caught in one spelling and not the other.
TAKES_A_CVAR = {"set", "seta", "toggle", "cvar_restart", "reset"}


def analyse(text: str, vocab: dict):
    """Both checks, over one bench script. Returns (findings, stats)."""
    findings = []
    stats = {"tokens": 0, "blocks": 0, "names": 0, "shell": 0, "unknown": 0,
             "cold": 0, "edges": 0}
    distinct = set()

    known = vocab["local"] | vocab["cgame"] | vocab["forwarded"]
    needs_client = vocab["cgame"] | vocab["forwarded"]

    blocks = parse_cfg_blocks(text)
    stats["blocks"] = len(blocks)
    stats["names"] = len({name for name, _, _ in blocks})

    # A cfg's first command that needs a client, and where its first wait is.
    cold_shape = {}

    for name, _, commands in blocks:
        first_needing = None
        seen_wait = False
        for line_no, command in commands:
            word = command.split()[0]
            if DOLLAR.search(word):
                stats["shell"] += 1
                continue
            stats["tokens"] += 1
            low = word.lower()
            distinct.add(low)
            if low == "wait":
                seen_wait = True
            if low not in known:
                stats["unknown"] += 1
                findings.append(
                    f"{BENCH}:{line_no}: {name} says \"{command}\" and nothing "
                    f"in this tree registers \"{word}\" - not a command, not a "
                    f"cvar, not a name the game module answers"
                )

            words = command.split()
            if low in TAKES_A_CVAR and len(words) > 1:
                second = words[1]
                if not DOLLAR.search(second):
                    stats["tokens"] += 1
                    distinct.add(second.lower())
                    if second.lower() not in known:
                        stats["unknown"] += 1
                        findings.append(
                            f"{BENCH}:{line_no}: {name} sets \"{second}\", and "
                            f"no Cvar_Get and no settings table in this tree "
                            f"declares it - a cvar nobody reads takes any value "
                            f"and changes nothing"
                        )
                else:
                    stats["shell"] += 1
            if not seen_wait and first_needing is None and low in needs_client:
                first_needing = (line_no, word)
        cold_shape[name] = first_needing

    # THE SECOND CHECK. Within one array literal, a +exec that follows a +map
    # with no +wait between them runs in the same pass of the console buffer as
    # the map command - which is before the client exists.
    for array_name, line_no, tokens in parse_arrays(text):
        # THE OTHER HALF OF THE BENCH'S CONSOLE. Roughly a tenth of what this
        # stand issues never goes through a cfg at all - it is written straight
        # into the engine's command line as +name, and a typo there is as silent
        # as a typo in a config.
        for index, token in enumerate(tokens):
            if not token.startswith("+") or len(token) < 2:
                continue
            word = token[1:]
            if DOLLAR.search(word):
                stats["shell"] += 1
                continue
            stats["tokens"] += 1
            distinct.add(word.lower())
            if word.lower() not in known:
                stats["unknown"] += 1
                findings.append(
                    f"{BENCH}:{line_no}: {array_name} passes \"{token}\" on the "
                    f"command line and nothing in this tree registers "
                    f"\"{word}\""
                )
            if word.lower() in TAKES_A_CVAR and index + 1 < len(tokens):
                second = tokens[index + 1]
                if DOLLAR.search(second):
                    stats["shell"] += 1
                    continue
                stats["tokens"] += 1
                distinct.add(second.lower())
                if second.lower() not in known:
                    stats["unknown"] += 1
                    findings.append(
                        f"{BENCH}:{line_no}: {array_name} sets \"{second}\" on "
                        f"the command line, and no Cvar_Get and no settings "
                        f"table in this tree declares it"
                    )

        after_map = False
        for token in tokens:
            if token == "+wait":
                after_map = False
                continue
            if token == "+map":
                after_map = True
                continue
            if token == "+exec":
                continue
            if not after_map:
                continue
            if not token.endswith(".cfg"):
                continue
            shape = cold_shape.get(token)
            if shape is None:
                continue
            stats["cold"] += 1
            findings.append(
                f"{BENCH}:{shape[0]}: {token} is exec'd from {array_name} at "
                f"line {line_no} with no +wait between the map and the exec, so "
                f"it runs before the client exists - and its first command that "
                f"needs one, \"{shape[1]}\", comes before its own first wait"
            )

        if tokens and tokens[-1].endswith(".cfg") and "+map" in tokens:
            stats["edges"] += 1

    stats["distinct"] = len(distinct)
    return findings, stats


# --------------------------------------------------------------------------
# The self-test, which runs every time.
# --------------------------------------------------------------------------

SELFTEST_VOCAB = {
    "local": {"set", "wait", "exec", "map", "screenshot_tga", "r_dynamiclight"},
    "cgame": set(),
    "forwarded": {"setviewpos"},
}

HEALTHY = '''
    {
        echo "set r_dynamiclight 0"
        echo "wait 30"
        echo "setviewpos 0 0 -15 0"
    } > "$RUN/base/df3_probe.cfg"

    INMAP_STEP+=( +wait 20 +map df3_room +exec df3_probe.cfg +wait 320 )
'''


def _mutate(text: str, old: str, new: str) -> str:
    assert text.count(old) == 1, old
    return text.replace(old, new)


def selftest() -> None:
    """Three mutations that have to be reported and one that has to not be.

    A GATE THAT FIRES ON HEALTHY CODE IS A GATE SOMEBODY TURNS OFF, so the
    fourth case is as load-bearing as the other three: the same forwarded
    command, with a wait in front of it, must produce nothing.
    """
    found, stats = analyse(HEALTHY, SELFTEST_VOCAB)
    assert not found, f"the healthy shape was reported: {found}"
    # Three echoed commands, r_dynamiclight after "set", and the four +names
    # of the step list: wait, map, exec, wait.
    assert stats["tokens"] == 8, stats
    assert stats["distinct"] == 6, stats
    assert stats["blocks"] == 1, stats

    # 1. A token nothing in the tree registers.
    bad = _mutate(HEALTHY, 'echo "wait 30"', 'echo "r_dynamicLLight 0"')
    found, _ = analyse(bad, SELFTEST_VOCAB)
    assert any("registers" in f for f in found), found

    # 2. The forwarded command before the config's first wait, exec'd cold.
    bad = _mutate(HEALTHY, 'echo "wait 30"\n        echo "setviewpos 0 0 -15 0"',
                  'echo "setviewpos 0 0 -15 0"\n        echo "wait 30"')
    found, _ = analyse(bad, SELFTEST_VOCAB)
    assert any("before the client exists" in f for f in found), found

    # 3. The same, with the step list broken across two physical lines - which
    #    is how every long step list in the bench is actually written, and what
    #    a line-at-a-time reader gets wrong.
    bad = _mutate(bad, "+map df3_room +exec df3_probe.cfg",
                  "+map df3_room\n        +exec df3_probe.cfg")
    found, _ = analyse(bad, SELFTEST_VOCAB)
    assert any("before the client exists" in f for f in found), found

    # 4. And the wait put back in front of it: nothing to report.
    good = _mutate(bad, 'echo "setviewpos 0 0 -15 0"\n        echo "wait 30"',
                   'echo "wait 30"\n        echo "setviewpos 0 0 -15 0"')
    found, _ = analyse(good, SELFTEST_VOCAB)
    assert not found, found


def main() -> int:
    selftest()

    root = Path(sys.argv[1] if len(sys.argv) > 1 else ".").resolve()
    bench = root / BENCH
    if not bench.is_file():
        print(f"no {BENCH} under {root}", file=sys.stderr)
        return 2

    vocab = read_vocabulary(root)
    if len(vocab["local"]) < 200:
        print(f"the dictionary came out at {len(vocab['local'])} local name(s), "
              f"which is too few to be the whole tree - the search found "
              f"nothing rather than nothing being there", file=sys.stderr)
        return 2

    findings, stats = analyse(bench.read_text(encoding="utf-8"), vocab)

    print(f"console vocabulary: {stats['distinct']} distinct token(s) in "
          f"command position over {stats['tokens']} use(s), "
          f"{stats['names']} cfg file(s) written by {stats['blocks']} block(s)")
    print(f"  dictionary: {len(vocab['local'])} local, {len(vocab['cgame'])} "
          f"cgame, {len(vocab['forwarded'])} forwarded")
    print(f"  skipped as assembled by the shell: {stats['shell']}")
    print(f"  step lists ending on a .cfg after a +map: {stats['edges']}")

    if findings:
        for line in findings:
            print(line, file=sys.stderr)
        print(f"FAILED: {stats['unknown']} unregistered name(s) and "
              f"{stats['cold']} config(s) run before the client that has to "
              f"answer them", file=sys.stderr)
        return 1

    print("OK: every console name the bench issues is answered by something, "
          "and no config runs before the client that has to answer it")
    return 0


if __name__ == "__main__":
    sys.exit(main())
