#!/usr/bin/env python3
"""Write ext_data/items.dat and ext_data/weapons.dat for the smoke fixture.

Both files are MANDATORY and neither has a compiled-in fallback. items.dat in
particular: bg_itemlist is declared empty and filled entirely from that file, so
without it every item has no classname, and G_InitGame stops at "Couldn't find
item for inventory 0" before the first frame. The engine ships no copy - the
retail assets do - which is why a fixture that owns no retail data has to write
its own.

WHY THIS IS GENERATED AND NOT CHECKED IN. The hand-written pair it replaces
covered exactly the weapons the fixture map needed and stopped at WP_TURRET. The
fixture map loaded, every lane was green, and the first real retail map died on

    ERROR: Couldn't find item for weapon 27

which is WP_SCEPTER: one of seven weapons past the end of the list. Nothing was
wrong with the engine. The table simply described a smaller game than the one it
was in, and no fixture could see that because every fixture used the same table.

So the list is read out of the sources it has to agree with - the WP_ enum in
weapons.h and the names g_itemLoad.cpp accepts - and a weapon added to either
one appears here without anyone remembering to add it.

WHERE THOSE SOURCES LIVE MOVED, AND THIS SCRIPT DOES NOT CARE. The two games
had different WP_ enumerations when this was written; ARC-12 brought them to
the same values and ARC-03 made weapons.h one file under src/game/common. So the
lookup takes the per-game copy when there is one and the shared copy otherwise.
g_itemLoad.cpp is still per game, and the ITEM tables it produces still differ
between the games - which is the half that has not changed: Outcast has no item
for six of the weapons the shared enumeration names. JK2's parser answers an unrecognised itemname with slot 0 and then
writes the block's type and tag into it, so an unknown entry does not get
ignored - it turns the null item into a weapon.

Usage:
    make_item_tables.py --game ja --out RUNDIR/base/ext_data [--repo PATH]
"""

import argparse
import os
import re
import sys

# WP_FOO -> ITM_FOO_PICKUP covers most of them. These are the ones where the
# item is not named after the weapon, taken from the retail tables.
NAME_EXCEPTIONS = {
    "WP_THERMAL": "ITM_THERMAL_DET_PICKUP",
    "WP_MELEE": "ITM_MELEE",
    "WP_CONCUSSION": "ITM_CONCUSSION_RIFLE_PICKUP",
}

# ONE CLASSNAME LONGER THAN THE LOADER'S OLD BOUND, ON PURPOSE.
#
# IT_ClassName used to compute a length, clamp it to 32 and print
# "WARNING: weaponclass too long in external ITEMS.DAT" - and then hand the
# WHOLE string to G_NewString, which allocates all of it. The clamp was read by
# nothing. Twelve bounds across these four loaders had that shape.
#
# Removing a warning is the kind of change that is invisible unless something
# is standing where it used to be printed, so the fixture puts an item there.
# The goodie key is the one to use: nothing in these maps spawns it by name, it
# registers no model, sound or icon, and G_InitGame asks for it by tag - so a
# name of any length reaches the loader and disturbs nothing else.
#
# The length is not decoration. It has to be at least 32 for the old bound to
# have fired - the loader compared strlen + 1 against 32 - and the lane also
# asks for the name this item USED to have, which is now nobody's classname.
# That probe has to answer "unknown item" and the full name has to answer
# nothing. One of the pair proves the string survives whole; the other proves
# the lane can see it when it does not.
LONG_CLASSNAME = "item_goodie_key_past_the_old_bound"
assert len(LONG_CLASSNAME) >= 32, LONG_CLASSNAME

# The holdables, which are not weapons and are not in the WP_ enum. G_InitGame
# walks every bit of the player's starting inventory and asks
# FindItemForInventory for each, so a missing one is fatal in the same way a
# missing weapon is. Both games take the same seven.
HOLDABLES = [
    ("ITM_BINOCULARS_PICKUP", "item_electrobinoculars", "INV_ELECTROBINOCULARS"),
    ("ITM_BACTA_PICKUP", "item_bacta_canister", "INV_BACTA_CANISTER"),
    ("ITM_SEEKER_PICKUP", "item_seeker", "INV_SEEKER"),
    ("ITM_LA_GOGGLES_PICKUP", "item_lightamp_goggles", "INV_LIGHTAMP_GOGGLES"),
    ("ITM_SENTRY_GUN_PICKUP", "item_sentry", "INV_SENTRY"),
    ("ITM_GOODIE_KEY_PICKUP", LONG_CLASSNAME, "INV_GOODIE_KEY"),
    ("ITM_SECURITY_KEY_PICKUP", "item_security_key", "INV_SECURITY_KEY"),
]

# One model for every weapon. cgame registers the weapon model the first time a
# weapon is drawn and stops with "Couldn't find weapon model" if the field is
# empty, so something has to be named; what it looks like is not what these
# lanes are about.
FIXTURE_WEAPON_MODEL = "models/players/df3/model.glm"


def game_header(repo, game, name):
    """This game's copy of a header, or the shared one if it has been merged.

    THE PER-GAME COPY WINS WHEN IT EXISTS. weapons.h was per game until ARC-12
    brought the two WP_ enumerations to the same values and ARC-03 made it one
    file under src/game/common; g_itemLoad.cpp is still per game. Looking for the
    per-game copy first and falling back means this script keeps telling the
    truth in both states, and keeps telling it if a header ever forks again -
    which is the case it exists for.
    """
    per_game = os.path.join(repo, "src", "game", game, "sim", name)
    if os.path.exists(per_game):
        return per_game
    shared = os.path.join(repo, "src", "game", "common", "sim", name)
    if os.path.exists(shared):
        return shared
    raise SystemExit("%s is in neither src/game/%s/sim nor src/game/common/sim"
                     % (name, game))


def weapon_enum(repo, game):
    """The WP_ enum in source order, minus the bookends."""
    path = game_header(repo, game, "weapons.h")
    text = open(path, encoding="latin-1").read()
    start = text.index("WP_NONE")
    end = text.index("WP_NUM_WEAPONS", start)
    names = []
    for name in re.findall(r"\bWP_[A-Z0-9_]+\b", text[start:end]):
        if name != "WP_NONE" and name not in names:
            names.append(name)
    if not names:
        raise SystemExit("no WP_ enum found in %s" % path)
    return names


def item_names(repo, game):
    """Every ITM_ name g_itemLoad.cpp will accept."""
    path = game_header(repo, game, "g_itemLoad.cpp")
    text = open(path, encoding="latin-1").read()
    return set(re.findall(r'"(ITM_[A-Z0-9_]+)"', text))


def item_for(weapon):
    return NAME_EXCEPTIONS.get(weapon, "ITM_" + weapon[len("WP_"):] + "_PICKUP")


def classname_for(weapon):
    return "weapon_" + weapon[len("WP_"):].lower()


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    # The lane needs the same string this file writes, and a second copy of it
    # in shell would be a second thing to keep in step. It asks instead.
    if "--print-long-classname" in sys.argv:
        print(LONG_CLASSNAME)
        return

    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, choices=("ja", "jo"))
    ap.add_argument("--out", required=True, help="directory to write into")
    ap.add_argument("--repo", default=os.path.abspath(os.path.join(here, "..", "..")))
    args = ap.parse_args()

    weapons = weapon_enum(args.repo, args.game)
    known = item_names(args.repo, args.game)

    covered, skipped = [], []
    for weapon in weapons:
        name = item_for(weapon)
        (covered if name in known else skipped).append((weapon, name))

    os.makedirs(args.out, exist_ok=True)

    header = (
        "# Generated by tools/verify/make_item_tables.py --game %s\n"
        "# Do not edit: the weapon list comes out of src/game/%s/sim/weapons.h and\n"
        "# the item names out of src/game/common/sim/g_itemLoad.cpp.\n"
        % (args.game, args.game)
    )

    with open(os.path.join(args.out, "items.dfscript"), "w") as f:
        f.write("@version 1\n@kind data\n\n" + header + "\nitems {\n")
        for weapon, name in covered:
            f.write(
                "\t%s {\n\t\tslot: %s\n\t\tclassname: %s\n"
                "\t\tkind: it_weapon\n\t\ttag: %s\n\t}\n"
                % (name.lower(), name.lower(), classname_for(weapon), weapon.lower())
            )
        for name, classname, tag in HOLDABLES:
            if name not in known:
                continue
            f.write(
                "\t%s {\n\t\tslot: %s\n\t\tclassname: %s\n"
                "\t\tkind: it_holdable\n\t\ttag: %s\n\t}\n"
                % (name.lower(), name.lower(), classname, tag.lower())
            )
        f.write("}\n")

    with open(os.path.join(args.out, "weapons.dfscript"), "w") as f:
        f.write("@version 1\n@kind data\n\n" + header + "\nweapons {\n")
        for weapon, _ in covered:
            f.write(
                "\t%s {\n\t\tslot: %s\n\t\tmodel: %s\n\t\tammo: ammo_none\n"
                "\t\tfire_time: 0\n\t\tdamage: 0\n\t}\n"
                % (weapon.lower(), weapon.lower(), FIXTURE_WEAPON_MODEL)
            )
        f.write("}\n")

    print("%s: %d weapon(s), %d holdable(s)" % (args.game, len(covered), len(HOLDABLES)))
    if skipped:
        # Named rather than silent. A weapon with no item name is one the game
        # cannot hand out at all, and if a map ever asks for one this line is
        # the first place to look.
        print("  no item name in this game, left out: %s"
              % ", ".join(w for w, _ in skipped), file=sys.stderr)


if __name__ == "__main__":
    main()
