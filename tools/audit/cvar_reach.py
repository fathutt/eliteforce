#!/usr/bin/env python3
"""Which settings are real, and which are a name with nothing behind it.

A setting that does nothing is worse than a setting that is absent. It appears
in the console's completion, it accepts a value, it is written to the config,
and a person who sets it believes he has changed something. The renderer
registers over two hundred of them, inherited from an OpenGL engine of 1999
through a Vulkan port, and nobody has ever counted how many are still connected
to anything.

So this counts. For each entry in the renderer's registration table it looks for
any OTHER use of the C variable - in the renderer, in the client, anywhere - and
for any use of the NAME through Cvar_VariableValue and its relatives, which is
how a cvar is read without touching its variable.

What it can and cannot say:

  read      the variable is used somewhere besides the table. The setting does
            something, or at least something looks at it.
  by name   nothing uses the variable, but the string is passed to one of the
            Cvar_Variable* functions. Also connected, just indirectly.
  UNREAD    neither. Nothing in this build can be looking at it.

UNREAD is a definite statement and the other two are not: "read" says the value
reaches an if, not that the if does anything useful. Whether a setting WORKS is
a question for the bench. Whether it is even wired up is this.

The list is not a failure by itself - a setting kept for a config's sake is a
decision, and the note beside r_DynamicGlowWidth in tr_init.cpp is exactly that
decision written down. What it is for is the settings screen: a screen offering
a row that does nothing is the same defect one layer up, and this says which
rows those would be.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TABLE = os.path.join(ROOT, "code", "rd-vulkan", "tr_init.cpp")

# Where a use could be. The renderer owns these cvars, but the client reads a
# few of them through its own copies, so both trees are searched.
TREES = (
    os.path.join(ROOT, "code"),
    os.path.join(ROOT, "games"),
    os.path.join(ROOT, "shared"),
)

SOURCE = (".c", ".cpp", ".h", ".hpp")

ENTRY = re.compile(r'\{\s*&(\w+)\s*,\s*"([^"]+)"\s*,\s*"([^"]*)"\s*,\s*([^,]+),', re.S)

# How a cvar is read without its variable.
BY_NAME = re.compile(r'Cvar_(?:Variable\w*|Get|Set\w*)\s*\(\s*"([^"]+)"')


# A mention inside a comment is not a use, and this is not pedantry: the very
# first run of this tool called r_ext_multitexture "read" because tr_shader.cpp
# carries the line
#
#     //if (r_ext_multitexture->integer) {
#
# which is the opposite of a use - it is somebody having switched the setting off
# and left the evidence. Comments are stripped before anything is counted.
def strip_comments(text):
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '/' and i + 1 < n:
            if text[i + 1] == '/':
                j = text.find('\n', i)
                i = n if j < 0 else j
                continue
            if text[i + 1] == '*':
                j = text.find('*/', i + 2)
                i = n if j < 0 else j + 2
                continue
        if c in '"\'':
            quote = c
            out.append(c)
            i += 1
            while i < n:
                if text[i] == '\\':
                    i += 2
                    continue
                out.append(text[i])
                if text[i] == quote:
                    i += 1
                    break
                i += 1
            continue
        out.append(c)
        i += 1
    return "".join(out)


# And string literals, for the same kind of reason one layer down.
#
# A C variable never appears inside a string, but its NAME does - the
# registration table carries both on one line:
#
#     { &r_ext_multitexture, "r_ext_multitexture", "1", ... }
#
# so counting the identifier over raw text finds that setting twice on its own
# registration line and calls it used. That is exactly the wrong answer for the
# one setting whose only other mention is a commented-out if.
#
# Reading BY NAME is a real thing and is counted, but from the unstripped text
# and by looking for the Cvar_Variable* calls that do it.
def strip_strings(text):
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c in '"\'':
            quote = c
            i += 1
            while i < n:
                if text[i] == '\\':
                    i += 2
                    continue
                if text[i] == quote:
                    i += 1
                    break
                i += 1
            out.append(' ')
            continue
        out.append(c)
        i += 1
    return "".join(out)


def sources():
    for tree in TREES:
        for dirpath, dirnames, filenames in os.walk(tree):
            dirnames[:] = [d for d in dirnames if d != "third_party"]
            for name in sorted(filenames):
                if name.endswith(SOURCE):
                    yield os.path.join(dirpath, name)


# The check has to be checked, and by construction rather than by looking at its
# output and nodding. Four cases, and each of the first three is a mistake this
# tool actually made before it was written down:
#
#   a plain read                    must count
#   a mention inside a comment      must NOT count - the first run called
#                                   r_ext_multitexture used because of one
#   the name on its own table line  must NOT count - it appears there twice,
#                                   once as &variable and once as a string
#   Cvar_VariableValue("name")      must count, as "by name"
#
# Without this the tool passes on any implementation, including one that answers
# "everything is read" - which is the answer it gave for two hundred and twenty
# settings on its first run, and which looked entirely reassuring.
SELFTEST = [
    ("a plain read", "if ( r_thing->integer ) { }", 1),
    ("a comment", "// if ( r_thing->integer ) { }", 0),
    ("a block comment", "/* r_thing->integer */", 0),
    ("its own table line",
     '{ &r_thing, "r_thing", "1", CVAR_ARCHIVE, "" },', 1),
    ("a string that merely names it", 'Com_Printf( "r_thing is set\\n" );', 0),
]


def selftest():
    bad = 0

    for what, source, wanted in SELFTEST:
        text = strip_strings(strip_comments(source))
        found = len(re.findall(r'\br_thing\b', text))
        if found != wanted:
            print("selftest: %s counted %d use(s), wanted %d" % (what, found, wanted))
            bad += 1

    by_name = BY_NAME.findall('x = Cvar_VariableIntegerValue( "r_named" );')
    if by_name != ["r_named"]:
        print("selftest: a read by name was not recognised: %r" % (by_name,))
        bad += 1

    if bad:
        print()
        print("%d selftest failure(s). The audit below cannot be trusted." % bad)
        return 1

    print("selftest: %d case(s), all counted as intended" % (len(SELFTEST) + 1))
    return 0


def main():
    if "--selftest" in sys.argv:
        return selftest()

    table_text = open(TABLE, encoding="utf-8", errors="replace").read()

    entries = []
    for match in ENTRY.finditer(table_text):
        entries.append((match.group(1), match.group(2), match.group(3),
                        " ".join(match.group(4).split())))

    if not entries:
        print("cvar_reach: no registration table found in %s" % TABLE, file=sys.stderr)
        return 1

    variables = {var for var, _n, _d, _f in entries}
    uses = {var: 0 for var in variables}
    names = set()

    for path in sources():
        raw = strip_comments(open(path, encoding="utf-8", errors="replace").read())
        text = strip_strings(raw)

        for hit in BY_NAME.finditer(raw):
            names.add(hit.group(1))

        # The table itself declares and registers every one of them, and those
        # are not uses. The declarations in tr_local.h are not uses either.
        skip_table = path == TABLE

        for var in variables:
            found = len(re.findall(r'\b%s\b' % re.escape(var), text))
            if not found:
                continue
            if skip_table:
                # One mention in the table, one in the definition above it.
                found -= 2
            elif path.endswith("tr_local.h") or path.endswith("vk_local.h"):
                found -= 1       # extern
            if found > 0:
                uses[var] += found

    unread = []
    by_name = []
    for var, name, default, flags in entries:
        if uses[var] > 0:
            continue
        if name in names:
            by_name.append((name, default, flags))
        else:
            unread.append((name, default, flags))

    print("%d setting(s) in the renderer's table" % len(entries))
    print("%d read through their variable" % (len(entries) - len(unread) - len(by_name)))
    print("%d read only by name" % len(by_name))
    print("%d UNREAD - nothing in this build looks at them" % len(unread))

    if by_name:
        print()
        print("read by name only:")
        for name, default, flags in sorted(by_name):
            print("  %-32s %-10s %s" % (name, default or '""', flags))

    if unread:
        print()
        print("UNREAD:")
        for name, default, flags in sorted(unread):
            latched = "  <- and latched, so it charges a restart for nothing" \
                if "CVAR_LATCH" in flags else ""
            print("  %-32s %-10s %s%s" % (name, default or '""', flags, latched))

    return 0


if __name__ == "__main__":
    sys.exit(main())
