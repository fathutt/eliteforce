#!/usr/bin/env python3
"""Every lane in the local run has a step in CI, and the pairing is written down.

The rule was already in the notes - a lane that lives on one machine stops
existing along with that machine - and seven lanes did not follow it. Three of
them measured things nothing else measures: the interface at 32:9, a game saved
and loaded, and the engine started with no material definitions at all. Nobody
noticed, because the local run is green and the local run is the one a person
watches.

Pairing them by parsing environment blocks was tried first and is worse than it
looks: local.sh sets some of its variables from shell arguments, several lanes
share a setting with a different lane, and a rule loose enough to pair them all
is loose enough to pair the wrong ones. So the pairing is a table, kept here.
The check is then mechanical and hard to fool: a stage with no entry fails, an
entry naming a step that is not in the workflow fails.

Adding a lane means adding a line here. That is the point - it is the moment
when "and put it in CI too" is either done or visibly not done.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LOCAL = os.path.join(ROOT, "tools", "ci", "local.sh")
WORKFLOW = os.path.join(ROOT, ".github", "workflows", "ci.yml")

# Local stage -> the name of the CI step that runs the same thing.
# None means the stage is a build or a tool run rather than a lane, and the
# reason is in the comment beside it.
PAIRS = {
    "policy":               "Policy checks (local.sh policy)",
    "release":              "Configure",
    "debug":                "Configure",
    "smokenoqueue":         "The same frames, without the upload queue",
    "smokelightvolume":     "A hand-built light beam, recognised and dropped",
    "smoketonemap":         "The tone curve between the scene and the interface",
    "smokeshadowmap":       "The shadow map, filled from a dynamic light",
    "smokecluster":         "Clustered lighting draws the same picture",
    "smokeprofile":         "The frame profile reports a running game",
    "windows":              "Configure",
    "sanitizers":           "Build with sanitizers",
    "tests":                "Unit tests (CMake / ctest)",
    "smoke":                "The engine draws on the Vulkan renderer",
    "smokedebug":           "The same frames with the asserts compiled in",
    "smokewide":            "The same frames, at 32:9",
    "smokeminlight":        "The light a model gets when the map gives it none",
    "smokegridhot":         "The light grid past the overbright break",
    "smokesun":             "The sun the map declares, reaching a model",
    "smokejo":             "The same frames, as Jedi Outcast",
    "smokesave":            "A game saved and loaded",
    "smokejosave":         "A game saved and loaded, as Jedi Outcast",
    "smokereplay":         "One tape, recorded and played back",
    "smokejoreplay":       "One tape, recorded and played back, as Jedi Outcast",
    "smokeskin":            "A skin that will not register",
    "smokeskinshift":       "Skin handles that do not shift",
    "smokelightmap":        "A map lit by its lightmap",
    "smokehdrlightmap":     "The world lit by an external HDR lightmap",
    "smokegamecmd":         "A console command reaching the game",
    "smokeshadow":          "No polygon reaches the renderer without a material",
    "smokecloud":           "An unimplemented entity type does not drop the level",
    "smokemapent":          "A model the map owns",
    "smokemenumodel":       "A model in a menu",
    "smokemenulight":       "A model in a menu, lit",
    "smokepbrchar":         "A character with a normal map",
    "smokevidrestart":      "The renderer torn down and rebuilt",
    "smokebloom":           "Bloom switched on without a restart",
    "smokescene":           "The scene attachments switched without a restart",
    "smokeao":              "Ambient occlusion, and an unoccluded surface reads one",
    "smokevsync":           "Vsync changed without a restart",
    "smokeresize":          "The window resized without a restart",
    "smokemsaa":            "The sample count changed without a restart",
    "smokedglow":           "Dynamic glow changed without a restart",
    "smokepicmip":          "Texture settings changed without a restart",
    "smokecubemap":         "Cubemaps generated and convolved",
    "smokealltargets":      "Every optional attachment at once",
    "smokedebugviews":      "Every lighting debug view",
    "smokerml":             "A document drawn through RmlUi",
    "smokermlmenu":         "A menu converted to a document",
    "smokermlsettings":     "The settings screen, shown and clicked",
    "smokeshield":          "The personal shield on a hit the armour absorbed",
    # The script lanes run locally in two halves (BENCH-TIME step 3); CI runs
    # each whole, which is both halves in one step.
    "smokescripta":         "A compiled script, run and photographed",
    "smokescriptb":         "A compiled script, run and photographed",
    "smokejoscripta":       "The same scripts, as Jedi Outcast",
    "smokejoscriptb":       "The same scripts, as Jedi Outcast",
    "smokenav":             "A character navigates along waypoints to his navgoal",
    "smoketurn":            "Turning on the spot, with and without turn animations",
    "smokelimbs":           "Who the story wants back in one piece",
    "smokejolimbs":         "Who the story wants back in one piece, in Outcast",
    "smokecutscene":        "A cutscene ended by holding a key, not tapping one",
    "smokejocutscene":      "A cutscene ended by holding a key, in Outcast",
    "smokeskyclouds":       "A sky with clouds on it, drawn and moving",
    "smokeshipsky":         "The kejim sky we ship, drawn and moving",
    "smokebackdrop":        "A surface shaded by view direction, and still",
    "smokemanifest":        "An install missing three of the five things we ship",
    "smokepatch":           "A curved surface, tessellated two ways",
    "smokepatchstitch":     "Two patches, and the crack between them closed",
    "smokesaveleak":        "One save loaded three times, and the zone after each",
    "smokelevelreset":      "Two maps back-to-back without unloading the game library",
    "smokejolevelreset":    "Two maps back-to-back without unloading the game library, in Outcast",
    "smokeerrdrop":         "ERR_DROP recovery mid-tick, on map load, and on corrupt save load",
    "smokejoerrdrop":       "ERR_DROP recovery mid-tick, on map load, and on corrupt save load, in Outcast",
    "smokeselect":          "The weapon picker, opened and photographed",
    "smokebigface":         "A planar face with more corners than the engine used to accept",
    "smokevertcolor":       "A model stage coloured by the vertex colour it has not got",
    "smokenomanifest":      "An install missing all of them",
    "smokesdlkey":          "A key that reached the engine through SDL",
    "smokeconfig":          "The settings file survives being renamed",
    "smokeoverride":        "A material shipped loose beats one inside a pk3",
    "smokeoverrideloose":   "Between two loose materials, which name wins",
    "smokeoverrideearly":   "A loose material named to sort first still beats a pk3",
    "smokeoverrideswapped": "The same two loose materials with their names exchanged",
    "smokesuffixmap":       "A normal map found by the name of its albedo",
    "smokesuffixnone":      "The same fixture with no such file to find",
    "smokegoggles":         "The light amplification goggles",
    "smoketransparency":    "Blending, against a backdrop of a known colour",
    "smokesoftparticles":   "Soft particles",
    "smokewater":           "Water",
    "smokewatersoftoff":    "The same water with soft particles off",
    "smokewatersky":        "What the water reflects",
    "smokewatermirror":     "What the water reflects out of the scene",
    "smokewaterstages":     "Water written the way retail writes it",
    "smokewaterfall":       "Water that falls",
    "smokewatersteep":      "A steep water surface, with nobody saying so",
    "smokestrings":         "One string table, two file formats",
    "smokeuiloc":           "The new interface reads its labels from a file",
    "smokejormlsettings":   "The same screens as Jedi Outcast",
    "smokefrontmenu":       "The front screen, put up by the engine",
    "smokedatapad":         "The datapad, filled by the client game",
    "smokeicons":           "The icon sheets, drawn and located",
    "smokeweather":         "Rain",
    "smoketcmod":           "Texture coordinates, moved and not moved",
    "smokedeform":          "Geometry deformed, and a control that must not move",
    "smokephys":            "Physical maps, unpacked six ways",
    "smokephysshaded":      "Physical maps, shaded",
    "smokepak":             "The same frames, out of an archive",
    "smokedfwgeo":          "Native .dfw collision.glb, normal welding, and EVO-01 walk invariance",
    "smokeretailfree":      "Retail-free e2e stack without pk3 (PIL-03)",
    "smokereference":       "Reference frames on lavapipe with tolerance (BEN-110)",
    "cmake4":               "Configured by a current CMake",
    "internallibs":         "Our own copies of the libraries, compiled",
    "internalpak":          "The same archive, on our own copies of the libraries",
    "internalimages":       "The same pictures, on our own copies of the libraries",
    "move":                 "The player moves",
    "smokesan":             "The same frames, under the sanitizers",
    "prepass":              "The depth prepass changes nothing",
    "fog":                  "Fog",
    "noassets":             "No assets at all",
    "badbsp":               "A map file broken on purpose",
}


def local_stages():
    """Both halves of the default run: the lanes and the heavy builds.

    They are two lists because they are run at two different moments - the
    lanes on every change, the builds before anything is called verified - but
    the rule that every one of them has a step in CI is the same for both, and
    a stage that fell out of the lane list into nothing would otherwise stop
    being checked here without anybody noticing.
    """
    text = open(LOCAL, encoding="utf-8").read()
    stages = []
    for name in ("LANE_STAGES", "BUILD_STAGES"):
        match = re.search(r"^%s=\(([^\n]*)\)" % name, text, re.M)
        if not match:
            raise SystemExit("local.sh: could not find %s" % name)
        stages += match.group(1).split()
    return stages


def workflow_steps():
    text = open(WORKFLOW, encoding="utf-8").read()
    return set(re.findall(r"^      - name: (.+)$", text, re.M))


def policy_uses_local_sh():
    """Verify the CI policy step invokes tools/ci/local.sh policy directly (CI-41/CI-44)."""
    text = open(WORKFLOW, encoding="utf-8").read()
    step = re.escape(PAIRS["policy"])
    m = re.search(
        r"^      - name: " + step + r"\n(.*?)(?=^      - |\Z)",
        text, re.M | re.S,
    )
    if not m:
        return False
    return bool(re.search(r"tools/ci/local\.sh\s+policy\b", m.group(1)))


def main():
    stages = local_stages()
    steps = workflow_steps()
    bad = 0

    for stage in stages:
        if stage not in PAIRS:
            print("%s runs locally and this table does not say what runs it in CI."
                  % stage)
            print("  Add it to PAIRS in tools/ci/check_lanes.py, naming the step.")
            bad += 1
            continue
        step = PAIRS[stage]
        if step not in steps:
            print("%s is paired with a CI step called %r, and no step has that name."
                  % (stage, step))
            bad += 1

    if PAIRS["policy"] in steps and not policy_uses_local_sh():
        print("policy step %r in ci.yml does not invoke tools/ci/local.sh policy."
              % PAIRS["policy"])
        bad += 1

    for stage in PAIRS:
        if stage not in stages:
            print("%s is in this table and not in local.sh's stage list." % stage)
            bad += 1

    if bad:
        print()
        print("A lane that lives on one machine stops existing along with it.")
        return 1

    print("checked %d stage(s), each one paired with a CI step" % len(stages))
    return 0


if __name__ == "__main__":
    sys.exit(main())
