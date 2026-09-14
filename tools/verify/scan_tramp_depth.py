#!/usr/bin/env python3
"""Trampolines whose pointer disagrees with the engine's: depth, then target.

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

AND THE POINTED-TO TYPE, which used to be the line here saying this does not
look at it. It does now, because it is the same question about the same
parameter and wanted no second file: where the depth agrees, the base type has
to agree too, ignoring const, signedness and the parameter's name. byte *
against char * is invisible to depth alone and means something quite different
at a boundary where the dispatcher casts by hand.

MEASURED, AND THE NUMBER IS THE POINT SINCE THE VERDICT IS ZERO: 141 pointer
parameters are compared this way and they fall into 21 distinct base-type
pairs, every one of which is a type against itself - char against char 76
times, int against int 15, vec3_t against vec3_t 6, and so on down to one
each. So the tree really does agree here; this is not a check that found
nothing because it looked at nothing, and the coverage line says which.

WHAT IT STILL DOES NOT CATCH: the LENGTH of what is pointed at. That was the
other half, and it is not checkable from signatures at all - it went to a
static_assert tying MAX_MAP_AREA_BYTES to MAX_MAP_AREAS instead.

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


def base(p):
    """The pointed-to type, with const, signedness and the name taken off."""
    p = re.sub(r'\[[^\]]*\]', '', p)
    toks = [t for t in re.split(r'[\s\*&]+', p)
            if t and t not in ('const', 'unsigned', 'signed', 'struct', 'enum', '...')]
    return toks[0] if toks else ''


def main():
    spec = importlib.util.spec_from_file_location(
        'tc', 'tools/verify/scan_tramp_const.py')
    tc = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tc)

    eng = tc.engine_decls()
    callee = tc.dispatcher_callees()
    found = 0
    compared = 0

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
                    if stars(x) != stars(y):
                        if (game, fn, i + 1) in ACCEPTED:
                            continue
                        found += 1
                        print('%s  %s -> %s -> %s  (%s)'
                              % (game, fn, sid, target, ef))
                        print('     parameter %d  DEPTH  trampoline: %-24s'
                              ' engine: %s' % (i + 1, x, y))
                        continue
                    if stars(x) == 0:
                        continue
                    compared += 1
                    if base(x) == base(y):
                        continue
                    found += 1
                    print('%s  %s -> %s -> %s  (%s)' % (game, fn, sid, target, ef))
                    print('     parameter %d  TARGET trampoline: %-24s engine: %s'
                          % (i + 1, x, y))
                break
        print('    [%s: %d trampolines, %d paired]' % (game, total, paired))

    print('    [%d pointer parameter(s) compared for target type, '
          '%d accepted depth row(s)]' % (compared, len(ACCEPTED)))
    print('--- trampoline pointers disagreeing with the engine: %d ---' % found)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
