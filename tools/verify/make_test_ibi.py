#!/usr/bin/env python3
"""A compiled ICARUS script, for a bench that has never run one.

ICARUS is the script interpreter every retail level is built out of: doors that
open on cue, characters that speak, the whole of what makes a level a level
rather than a room. This bench has never executed a line of it. The fixture map
has no script, and the only way to reach the interpreter was to load a retail
map - which is exactly the position the weather code, the menu model and the
light amplification goggles were in before each of them turned out to be
broken.

The blocker was that scripts are compiled: the game reads .ibi, and the
compiler that makes one is a separate tool nobody has. So this writes the .ibi
directly. The format is four fields and a loop:

    header      "IBI\\0"                    4 bytes
                version                    float, 1.57
    block       id                         int
                member count               int
                flags                      unsigned char
      member    id                         int
                size                       int
                data                       size bytes

THE IDS ARE READ OUT OF THE ENGINE, not written down here. They are two
unnumbered C enums - a token block and an id block, the second starting where
the first ends - so writing "print is 29" would be right until somebody adds a
token, and then every script this makes would silently mean something else. The
parse below is small and exact, and it fails loudly if the enums move.

    make_test_ibi.py <out.ibi> [--print TEXT] [--wait MS] [--bad-group NAME]
                               [--set NAME=VALUE] [--loop N ... --end-loop]
                               [--print-get TK_FLOAT:NAME]
                               [--remove NAME] [--kill NAME] [--run SCRIPT]
                               [--affect NAME[:TYPE_FLUSH|:TYPE_INSERT]]
                               [--move X,Y,Z:DURATION]
    make_test_ibi.py --check

--bad-group writes wait("NAME") against a task group that was never declared.
That is not a mistake in the fixture: it is the one path in the interpreter
that fails and says nothing, and a lane needs to be able to produce it.

--set writes set( "NAME", "VALUE" ), which is how a level says everything it
says about a character. Raven's own scripts/common/nodismember.ibi is exactly
one of these - set( "SET_DISMEMBERABLE", "false" ) - hung on Tavion's
spawnscript in bespin_platform, and until now nothing here could write one.
"""

import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
HEADER = os.path.join(ROOT, "src", "game", "ja", "icarus", "IcarusImplementation.h")

IBI_VERSION = 1.57


def read_ids(path=HEADER):
    """The two enums, in the order the compiler numbered them.

    The first ends at NUM_USER_TOKENS and the second starts there, which is the
    whole reason this cannot be a table of literals: the ids of every command
    depend on how many tokens come before them.
    """
    text = open(path, encoding="latin-1").read()

    ids = {}
    value = 0
    started = False

    for line in text.split("\n"):
        line = line.split("//")[0].strip().rstrip(",")
        if not line:
            continue

        if line.startswith("TK_EOF"):
            started = True
            ids["TK_EOF"] = -1
            value = 0
            continue

        if not started:
            continue

        m = re.match(r"^([A-Z][A-Z0-9_]*)\s*=\s*([A-Za-z_][A-Za-z0-9_]*)$", line)
        if m:
            name, other = m.groups()
            if other not in ids:
                raise ValueError("%s is defined as %s, which has not been seen"
                                 % (name, other))
            ids[name] = ids[other]
            value = ids[other] + 1
            continue

        m = re.match(r"^([A-Z][A-Z0-9_]*)$", line)
        if m:
            ids[m.group(1)] = value
            value += 1
            continue

        if line.startswith("}"):
            # Two enums, not one, and the second is why this does not stop at
            # ID_EOF any more. The type constants - TYPE_ENABLE and its
            # neighbours - start at NUM_IDS, so their numbering depends on the
            # command enum exactly the way the command enum depends on the token
            # one. A camera() block carries its type as a float member, so
            # writing one means knowing that number, and knowing it means
            # reading it out of the same header rather than writing it down.
            if "TYPE_EOF" in ids:
                break

    for needed in ("TK_STRING", "TK_FLOAT", "ID_PRINT", "ID_WAIT", "ID_SET",
                   "ID_CAMERA", "ID_USE", "ID_AFFECT", "ID_SOUND", "ID_TASK", "ID_DO", "ID_SIGNAL", "ID_WAITSIGNAL", "ID_DECLARE", "ID_IF", "ID_ELSE", "ID_BLOCK_END", "TK_EQUALS",
                   "ID_LOOP", "ID_GET", "ID_REMOVE", "ID_KILL", "ID_MOVE", "TYPE_INSERT",
                   "ID_RUN", "ID_PLAY", "ID_ROTATE", "ID_TAG", "ID_RANDOM",
                   "TK_VECTOR",
                   "ID_EOF", "TYPE_ENABLE", "TYPE_FLUSH"):
        if needed not in ids:
            raise ValueError("%s is not in %s - the enums have moved"
                             % (needed, path))

    return ids


def member(member_id, data):
    return struct.pack("<ii", member_id, len(data)) + data


def block(block_id, members, flags=0):
    out = struct.pack("<iiB", block_id, len(members), flags)
    return out + b"".join(members)


def build(ids, statements):
    """statements is a list of (kind, value) IN THE ORDER THEY WERE ASKED FOR.

    The order is the whole point, and the first version of this got it wrong by
    grouping prints and waits separately. A script is a sequence: "wait two
    seconds, then say something" and "say something, then wait two seconds" are
    different programs, and only one of them can be photographed - the other
    speaks while the client is still loading the map and nobody is looking.
    """
    out = b"IBI\0" + struct.pack("<f", IBI_VERSION)

    for kind, value in statements:
        if kind == "print":
            data = value.encode("latin-1") + b"\0"
            out += block(ids["ID_PRINT"], [member(ids["TK_STRING"], data)])
        elif kind == "wait":
            out += block(ids["ID_WAIT"],
                         [member(ids["TK_FLOAT"],
                                 struct.pack("<f", float(value)))])
        elif kind == "wait-random":
            # wait( random( MIN, MAX ) ) - a wait whose duration is rolled, and
            # the one place in this interpreter where a member's DATA is not the
            # data on disk.
            #
            # CBlockMember::ReadMember has a special case for ID_RANDOM: it
            # reads the id and the length, ignores the four bytes that follow,
            # and writes the game's MaxFloat() into the member instead. That
            # value is a SENTINEL meaning "not rolled yet", and CTaskManager::
            # Wait keys on it - if the data still equals MaxFloat() it rolls,
            # stores the result back in member zero, and on completion puts the
            # sentinel back so a loop re-rolls.
            #
            # So the four payload bytes here are written and never read, and
            # they are written anyway because the stream position advances past
            # them: the member is id, length, and length bytes, like every
            # other, and only its CONTENT is replaced.
            #
            # WHY THIS FIXTURE EXISTS. The sentinel is a number, it is compared
            # with ==, and the two games do not use the same one: Academy asks
            # the game (MaxFloat, 34000000, with Raven's own "CHANGE!" beside
            # it) and Outcast writes Q3_INFINITE, 16777216. Merging the two
            # interpreters means choosing, and a wrong choice does not crash -
            # the first check finds data that does not equal the sentinel, uses
            # the sentinel itself as the duration, and waits thirty-four million
            # milliseconds. The script simply never continues.
            lo, _, hi = value.partition(":")
            out += block(ids["ID_WAIT"],
                         [member(ids["ID_RANDOM"], struct.pack("<f", 0.0)),
                          member(ids["TK_FLOAT"], struct.pack("<f", float(lo))),
                          member(ids["TK_FLOAT"], struct.pack("<f", float(hi)))])
        elif kind == "set":
            name, _, val = value.partition("=")
            out += block(ids["ID_SET"],
                         [member(ids["TK_STRING"],
                                 name.encode("latin-1") + b"\0"),
                          member(ids["TK_STRING"],
                                 val.encode("latin-1") + b"\0")])
        elif kind == "if":
            # if ( A op B ) { ... } [ else { ... } ]
            #
            # Three members and then a frame: the first operand, then a member
            # whose ID *is* the operator - TK_EQUALS and friends, with no data
            # at all - and then the second operand. CSequencer::CheckIf reads
            # them in that order and switches on the middle one's id, which is
            # why the operator is a member rather than a value inside one.
            left, oper, right = value.split(":", 2)
            out += block(ids["ID_IF"],
                         [member(ids["TK_STRING"], left.encode("latin-1") + b"\0"),
                          member(ids[oper], b""),
                          member(ids["TK_STRING"], right.encode("latin-1") + b"\0")])
        elif kind == "loop":
            # loop( COUNT ) { ... }
            #
            # One float member and then a frame, closed by an ID_BLOCK_END the
            # same way task() and affect() close theirs. What is NOT here is the
            # loop's identifier: CSequencer::ParseLoop appends one itself -
            # block->Write( TK_FLOAT, sequence->GetID() ) - after reading the
            # count, so a fixture that wrote two floats would be handing the
            # engine a count it never asked for and the iteration number would
            # come out of the wrong member.
            #
            # member 0 may also be an ID_RANDOM marker followed by a min and a
            # max, which is the form a compiler emits for loop( random(2,5) ).
            # Not written here on purpose: a fixture whose iteration count the
            # machine chooses cannot be counted in the log.
            out += block(ids["ID_LOOP"],
                         [member(ids["TK_FLOAT"],
                                 struct.pack("<f", float(value)))])
        elif kind == "end-loop":
            out += block(ids["ID_BLOCK_END"], [])
        elif kind == "print-get":
            # print( get( TYPE, NAME ) ) - and get() is the first EXPRESSION
            # this file has written.
            #
            # Every statement above is a block whose members are values. get()
            # is not a block at all: it is three members sitting where one value
            # would be - a marker whose id IS ID_GET and which carries no data,
            # then the type as a float, then the name. CTaskManager::Get asks
            # whether the member it is about to read is that marker, and if it
            # is, walks past it and takes the two behind it. So the same three
            # members can be dropped into any argument of any command, which is
            # what makes get() worth building: it unlocks the operand side of
            # every statement here rather than adding one more statement.
            #
            # The type is a TOKEN id - TK_FLOAT or TK_STRING - like declare()'s
            # and unlike camera()'s, and the two are read out of the header the
            # same way everything else in this file is.
            kind_name, _, name = value.partition(":")
            out += block(ids["ID_PRINT"],
                         [member(ids["ID_GET"], b""),
                          member(ids["TK_FLOAT"],
                                 struct.pack("<f", float(ids[kind_name]))),
                          member(ids["TK_STRING"],
                                 name.encode("latin-1") + b"\0")])
        elif kind == "else":
            out += block(ids["ID_ELSE"], [])
        elif kind == "declare":
            # declare( TYPE, NAME ): a float naming the type, then the name.
            #
            # The type is a TOKEN id rather than one of the TYPE_ constants -
            # CQuake3GameInterface::DeclareVariable switches on TK_FLOAT and
            # TK_STRING - which is worth saying out loud, because every other
            # command in this file that carries a "type" carries the other kind.
            # Reading it wrong would declare a variable of a type nothing uses
            # and the log line would still look right.
            kind_name, _, var = value.partition(":")
            out += block(ids["ID_DECLARE"],
                         [member(ids["TK_FLOAT"],
                                 struct.pack("<f", float(ids[kind_name]))),
                          member(ids["TK_STRING"],
                                 var.encode("latin-1") + b"\0")])
        elif kind in ("signal", "waitsignal"):
            # signal( NAME ) and waitsignal( NAME ): one string each.
            #
            # Signals LATCH. CIcarus::Signal writes the name into a map,
            # CheckSignal only asks whether it is there, and it is WaitSignal
            # that erases it. So one script can raise a signal and then wait on
            # it: the wait finds it already standing and goes straight through.
            # That is what makes a fixture for these two possible with a single
            # participant, and it was read out of IcarusImplementation.cpp rather
            # than assumed - a signal that did not latch would need two.
            data = value.encode("latin-1") + b"\0"
            out += block(ids["ID_SIGNAL" if kind == "signal" else "ID_WAITSIGNAL"],
                         [member(ids["TK_STRING"], data)])
        elif kind == "task":
            # task( NAME ) { ... }: the same framing as affect - member 0 names
            # the group, and CSequencer::ParseTask routes the statements that
            # follow into a sequence of their own until an ID_BLOCK_END.
            #
            # The difference from affect is WHEN the body runs. affect hands its
            # block to another entity and it goes at once; a task group is stored
            # and does nothing until a do() asks for it by name. That gap is the
            # whole reason these two commands are worth a fixture: a scripted
            # sequence that quietly stops is a do() that found no group.
            data = value.encode("latin-1") + b"\0"
            out += block(ids["ID_TASK"], [member(ids["TK_STRING"], data)])
        elif kind == "end-task":
            out += block(ids["ID_BLOCK_END"], [])
        elif kind == "do":
            data = value.encode("latin-1") + b"\0"
            out += block(ids["ID_DO"], [member(ids["TK_STRING"], data)])
        elif kind == "sound":
            # sound( CHANNEL, FILE ): two strings, in that order.
            #
            # The order is worth pinning to the code rather than to memory,
            # because the two are read into sVal and sVal2 and then handed on
            # SWAPPED: PlayIcarusSound( guid, owner, sVal2, sVal ), whose
            # parameters are ( name, channel ). So member 0 is the channel and
            # member 1 is the file, and the log line prints them in member order.
            channel, _, path = value.partition(":")
            out += block(ids["ID_SOUND"],
                         [member(ids["TK_STRING"],
                                 channel.encode("latin-1") + b"\0"),
                          member(ids["TK_STRING"],
                                 path.encode("latin-1") + b"\0")])
        elif kind == "play":
            # play( TYPE, FILE ): two strings, and the ORDER IS NOT sound()'s.
            #
            # These two commands look like twins - two strings, one log line -
            # and they are not. CTaskManager::Play reads sVal then sVal2 and
            # passes them ON in that order: Play( guid, owner, sVal, sVal2 )
            # against a signature of ( type, name ). CTaskManager::PlayIcarusSound
            # one screen away reads the same two members and hands them over
            # SWAPPED. So member 0 is the TYPE here and the CHANNEL there, and a
            # fixture written from memory of the neighbour gets both backwards
            # and still prints a plausible log line.
            #
            # The type is a string rather than one of the TYPE_ constants, which
            # is worth saying because every other type in this file is a number
            # out of the header. Q3_Interface compares it with Q_stricmp against
            # the literal "PLAY_ROFF", so it is data, not an enum.
            type_name, _, path = value.partition(":")
            out += block(ids["ID_PLAY"],
                         [member(ids["TK_STRING"],
                                 type_name.encode("latin-1") + b"\0"),
                          member(ids["TK_STRING"],
                                 path.encode("latin-1") + b"\0")])
        elif kind == "affect":
            # affect( NAME, FLUSH ) {  ... }
            #
            # Two members and then a BLOCK of its own: the statements that follow
            # belong to the affected entity, and CSequencer::Route reads them out
            # of the stream until it meets an ID_BLOCK_END with the AFFECT flag
            # set. So this is the first statement here that FRAMES others, and
            # --end-affect writes the frame's other half.
            #
            # THE TYPE IS READ, AND THIS NOTE USED TO SAY IT WAS NOT.
            #
            # ParseAffect really does ignore it: it takes the name from member 0
            # and goes. But parsing is not where affect's type is used.
            # CSequencer::CheckAffect - the runtime pre-processor - reads member
            # 1 as the type and member 2 as an id, and hands both to
            # CSequencer::Affect, which switches: TYPE_FLUSH calls Flush() on the
            # target's sequencer and clears SQ_PENDING, TYPE_INSERT calls Recall()
            # and does not flush. So the type decides whether affect THROWS AWAY
            # what that entity was already doing or queues in front of it.
            #
            # Member 2 is not written here because ParseAffect appends it -
            # block->Write( TK_FLOAT, (float) ret ) after AddAffect - exactly the
            # way ParseLoop appends its loop id. A fixture that wrote three
            # members would be handing the engine an id it never asked for.
            #
            # The old note is left described rather than deleted: read as "the
            # type is not used", it nearly cost a fixture that depends on it.
            name, _, type_name = value.partition(":")
            if not type_name:
                type_name = "TYPE_FLUSH"
            data = name.encode("latin-1") + b"\0"
            out += block(ids["ID_AFFECT"],
                         [member(ids["TK_STRING"], data),
                          member(ids["TK_FLOAT"],
                                 struct.pack("<f", float(ids[type_name])))])
        elif kind == "end-affect":
            out += block(ids["ID_BLOCK_END"], [])
        elif kind in ("remove", "kill"):
            # remove( NAME ) and kill( NAME ): one string each, the same shape as
            # use(), and the same lookup behind it - GetByName upper-cases what
            # it is given and searches a list the map's entities put themselves
            # into under script_targetname.
            #
            # The two are not the same command in the game, though the block is
            # identical: Remove frees the entity, Kill damages it to death. On a
            # misc_model_breakable both end with nothing on screen, which is why
            # a fixture can hold them together - see the note in the lane.
            data = value.encode("latin-1") + b"\0"
            out += block(ids["ID_REMOVE" if kind == "remove" else "ID_KILL"],
                         [member(ids["TK_STRING"], data)])
        elif kind == "move":
            # move( <X Y Z>, DURATION )
            #
            # The first vector this file has written, and the shape is worth
            # pinning because the engine reads vectors TWO DIFFERENT WAYS.
            # CTaskManager::GetVector takes the member's DATA and compares it to
            # TK_VECTOR; CSequencer::EvaluateConditional takes the member's ID
            # and switches on it. So the marker is written with TK_VECTOR in
            # BOTH places - id and payload - and then satisfies either reader.
            # Getting this from one of them alone would produce a fixture that
            # works in one command and silently misparses in another.
            #
            # Three floats follow, then the duration. Move calls GetVector a
            # SECOND time to see whether an angles vector is there, and that call
            # lands on the duration: it reads the duration as a float, finds it is
            # not TK_VECTOR, and backs out. That is how the two-argument form is
            # told from the three-argument one, and it means a duration that
            # happened to equal TK_VECTOR's own number would be read as a vector.
            # Ours is a thousand milliseconds and the tokens are under twenty.
            where, _, duration = value.partition(":")
            x, y, z = [float(v) for v in where.split(",")]
            out += block(ids["ID_MOVE"],
                         [member(ids["TK_VECTOR"],
                                 struct.pack("<f", float(ids["TK_VECTOR"]))),
                          member(ids["TK_FLOAT"], struct.pack("<f", x)),
                          member(ids["TK_FLOAT"], struct.pack("<f", y)),
                          member(ids["TK_FLOAT"], struct.pack("<f", z)),
                          member(ids["TK_FLOAT"],
                                 struct.pack("<f", float(duration)))])
        elif kind == "rotate":
            # rotate( <X,Y,Z>, DURATION ) - the same shape as move() and NOT the
            # same log line, which is the part worth pinning.
            #
            # CTaskManager::Rotate reads a vector and a float exactly the way
            # Move does, so the members are identical: the TK_VECTOR marker
            # written as both id and payload, three floats, then the duration.
            # But the two print differently, and a fixture that asserted move's
            # spelling here would be red for a reason that has nothing to do
            # with rotation:
            #
            #     move( <%f %f %f>, %f );      spaces, and a float duration
            #     rotate( <%f,%f,%f>, %d);     COMMAS, an INT duration, and no
            #                                  space before the semicolon
            #
            # THERE IS ALSO A TAG FORM, and this does not write it. Rotate first
            # asks Check( ID_TAG, ... ); if that member is there it reads a name
            # and a lookup and asks the game for a tag's angles instead. Writing
            # it needs an entity with a tag on it, which this bench's props do
            # not have, so the form is named here rather than half-supported.
            where, _, duration = value.partition(":")
            x, y, z = [float(v) for v in where.split(",")]
            out += block(ids["ID_ROTATE"],
                         [member(ids["TK_VECTOR"],
                                 struct.pack("<f", float(ids["TK_VECTOR"]))),
                          member(ids["TK_FLOAT"], struct.pack("<f", x)),
                          member(ids["TK_FLOAT"], struct.pack("<f", y)),
                          member(ids["TK_FLOAT"], struct.pack("<f", z)),
                          member(ids["TK_FLOAT"],
                                 struct.pack("<f", float(duration)))])
        elif kind == "run":
            # run( NAME ): one string, and the only statement here that pulls in
            # ANOTHER compiled file.
            #
            # CSequencer::ParseRun strips the extension from what it is given,
            # asks the game to load it, and splices the result in as a new
            # stream - so the statements of the second file run as if they had
            # been written where the run() stands. A name that does not resolve
            # is the one failure it is loud about: "'%s' : could not open file".
            data = value.encode("latin-1") + b"\0"
            out += block(ids["ID_RUN"], [member(ids["TK_STRING"], data)])
        elif kind == "use":
            # use( NAME ): one string, the targetname of the thing to poke.
            # CQuake3GameInterface::GetByName upper-cases what it is given and
            # looks it up in a list keyed by targetname, so the fixture map has
            # to give something one - see make_test_bsp.py's --prop.
            data = value.encode("latin-1") + b"\0"
            out += block(ids["ID_USE"], [member(ids["TK_STRING"], data)])
        elif kind == "camera-enable":
            # The simplest camera command there is: one float member naming the
            # type, and no arguments after it. Every other form of camera()
            # takes vectors and durations; ENABLE takes nothing, which makes it
            # the one to build a fixture out of first - CTaskManager::Camera
            # reads the type and switches, so a fixture that gets the type
            # across has proved the shape of all fourteen of them.
            out += block(ids["ID_CAMERA"],
                         [member(ids["TK_FLOAT"],
                                 struct.pack("<f", float(ids["TYPE_ENABLE"])))])
        elif kind == "bad-group":
            data = value.encode("latin-1") + b"\0"
            out += block(ids["ID_WAIT"], [member(ids["TK_STRING"], data)])
        else:
            raise ValueError("unknown statement %s" % kind)

    return out


def check():
    """The ids parse, and they parse to what the engine says they are.

    Written as an equality against the numbers this file was developed with
    rather than as "it did not throw": a parse that silently returned an empty
    table would also not throw, and every script it made would then be blocks
    of id zero.
    """
    ids = read_ids()

    expected = {"TK_STRING": 4, "TK_FLOAT": 6, "TK_IDENTIFIER": 7,
                "NUM_USER_TOKENS": 19, "ID_AFFECT": 19, "ID_PRINT": 29,
                "ID_WAIT": 23, "ID_SET": 26, "ID_EOF": 50}

    bad = []
    for name, want in sorted(expected.items()):
        got = ids.get(name)
        print("%-18s %s" % (name, got))
        if got != want:
            bad.append("%s is %s, expected %s" % (name, got, want))

    if bad:
        for b in bad:
            print(b, file=sys.stderr)
        print("The ids the engine gives its commands have moved. That is not "
              "necessarily wrong - but every .ibi this tool has written means "
              "something else now, so the numbers above have to be checked "
              "against IcarusImplementation.h before this line is updated.",
              file=sys.stderr)
        return 1

    return 0


def main(argv):
    if len(argv) == 2 and argv[1] == "--check":
        return check()

    if len(argv) < 2:
        print(__doc__.strip().split("\n\n")[-1], file=sys.stderr)
        return 2

    out_path = argv[1]
    statements = []

    i = 2
    while i < len(argv):
        if argv[i] in ("--print", "--wait", "--bad-group", "--set", "--use"):
            statements.append((argv[i][2:], argv[i + 1]))
            i += 2
        elif argv[i] == "--if":
            statements.append(("if", argv[i + 1]))
            i += 2
        elif argv[i] == "--run":
            statements.append(("run", argv[i + 1]))
            i += 2
        elif argv[i] in ("--remove", "--kill"):
            statements.append((argv[i][2:], argv[i + 1]))
            i += 2
        elif argv[i] == "--move":
            statements.append(("move", argv[i + 1]))
            i += 2
        elif argv[i] == "--loop":
            statements.append(("loop", argv[i + 1]))
            i += 2
        elif argv[i] == "--end-loop":
            statements.append(("end-loop", ""))
            i += 1
        elif argv[i] == "--print-get":
            statements.append(("print-get", argv[i + 1]))
            i += 2
        elif argv[i] == "--else":
            statements.append(("else", ""))
            i += 1
        elif argv[i] == "--end-if":
            statements.append(("end-task", ""))
            i += 1
        elif argv[i] == "--declare":
            statements.append(("declare", argv[i + 1]))
            i += 2
        elif argv[i] in ("--signal", "--waitsignal"):
            statements.append((argv[i][2:], argv[i + 1]))
            i += 2
        elif argv[i] in ("--task", "--do"):
            statements.append((argv[i][2:], argv[i + 1]))
            i += 2
        elif argv[i] == "--end-task":
            statements.append(("end-task", ""))
            i += 1
        elif argv[i] == "--sound":
            statements.append(("sound", argv[i + 1]))
            i += 2
        elif argv[i] == "--wait-random":
            statements.append(("wait-random", argv[i + 1]))
            i += 2
        elif argv[i] == "--rotate":
            statements.append(("rotate", argv[i + 1]))
            i += 2
        elif argv[i] == "--play":
            statements.append(("play", argv[i + 1]))
            i += 2
        elif argv[i] == "--affect":
            statements.append(("affect", argv[i + 1]))
            i += 2
        elif argv[i] == "--end-affect":
            statements.append(("end-affect", ""))
            i += 1
        elif argv[i] == "--camera-enable":
            # No operand: the type IS the command here.
            statements.append(("camera-enable", ""))
            i += 1
        else:
            print("unknown argument %s" % argv[i], file=sys.stderr)
            return 2

    if not statements:
        statements = [("print", "DF3 SCRIPT RAN")]

    data = build(read_ids(), statements)

    directory = os.path.dirname(out_path)
    if directory:
        os.makedirs(directory, exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(data)

    print("%s: %d byte(s), %d statement(s)"
          % (out_path, len(data), len(statements)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
