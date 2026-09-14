#!/usr/bin/env python3
"""Trampolines whose pointer is a different DEPTH from the engine's.

THE COMPILER SEES NONE OF THIS. cgame reaches the engine through numbered
syscalls, and the dispatcher casts every argument back out by hand:

    case CG_ANYLANGUAGE_READFROMSTRING:
        return re.AnyLanguage_ReadCharFromString( (char *) VMA(1), ... );

A cast is not a check. Hand that case a char ** and it will decode the bytes
OF THE POINTER as UTF-8 and return a codepoint made of an address, and every
stage between the two ends - the game's own compiler, the linker, the
dispatcher - is happy.

This counts indirections on each side and reports the ones that disagree. An
array parameter counts as one, because that is what it decays to.

WHAT IT FOUND, and the ratio is the useful part: four rows, of which ONE was a
fault and three are correct by representation. The three are named here rather
than filtered by a pattern, because each is a different reason and a pattern
would hide the next one that is not like them:

  cgi_UI_Menu_Paint      void *menu     against intptr_t handle, both games.
        An opaque menu handle. Q_syscall takes intptr_t and the engine turns it
        straight back into an integer - CL_HudPaintMenu does (int)handle - 1 -
        so nothing is ever dereferenced. Loose, and it works because a pointer
        and an intptr_t are the same width.

  cgi_UI_GetMenuItemInfo vec4_t color   against vec4_t *color, Academy.
        float * against float (*)[4]. The game's caller has a real vec4_t and
        passes it, so the address is the same address either way, and
        HL_GetItemInfo writing (*color)[0..3] lands in the same four floats.
        Correct by representation, not by type.

WHAT IT DOES NOT CATCH: anything about the pointed-to type. byte * against
char * has the same depth and is not looked at here. Nor is the length of what
is pointed to, which is the other half of this boundary and is not checked by
anything at all.

    python3 tools/verify/scan_tramp_depth.py

Exit 1 on a row that is not one of the accepted three.
"""
import re
import sys
import importlib.util

# ACCEPTED, with the reasons in the docstring above. Game, trampoline,
# 1-based parameter.
ACCEPTED = {
    ('jo', 'cgi_UI_Menu_Paint', 1),
    ('ja', 'cgi_UI_Menu_Paint', 1),
    ('ja', 'cgi_UI_GetMenuItemInfo', 7),
}

# A parameter list can hold a default-value comment, and that comment carries
# asterisks: "const float scale /*= 1.0f*/" counts two of them and looks like a
# pointer to a pointer. Six of the thirteen rows the first version of this
# printed were that, which is a statement about the scan and not about the
# tree.
JUNK = ('', '0', 'void', '...')


def clean(p):
    p = re.sub(r'/\*.*?\*/', '', p, flags=re.S)
    p = re.sub(r'=.*$', '', p)
    return ' '.join(p.split())


def stars(p):
    return re.sub(r'\[[^\]]*\]', '*', p).count('*')


def main():
    spec = importlib.util.spec_from_file_location(
        'tc', 'tools/verify/scan_tramp_const.py')
    tc = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tc)

    eng = tc.engine_decls()
    callee = tc.dispatcher_callees()
    found = 0

    for game in ('jo', 'ja'):
        paired = total = 0
        for fn, (params, sid) in sorted(tc.trampolines(game).items()):
            total += 1
            target = next((c for c in callee.get(sid, []) if c in eng), None)
            if not target:
                continue
            paired += 1
            pa = [clean(x) for x in tc.split_params(params)]
            for ef, ep in sorted(eng[target]):
                pb = [clean(y) for y in tc.split_params(ep)]
                for i, (x, y) in enumerate(zip(pa, pb)):
                    if x in JUNK or y in JUNK:
                        continue
                    if stars(x) == stars(y):
                        continue
                    if (game, fn, i + 1) in ACCEPTED:
                        continue
                    found += 1
                    print('%s  %s -> %s -> %s  (%s)' % (game, fn, sid, target, ef))
                    print('     parameter %d  trampoline: %-28s engine: %s'
                          % (i + 1, x, y))
                break
        print('    [%s: %d trampolines, %d paired]' % (game, total, paired))

    print('    [%d accepted row(s), named in the docstring]' % len(ACCEPTED))
    print('--- trampolines at a different pointer depth from the engine: %d ---'
          % found)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
