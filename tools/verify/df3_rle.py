#!/usr/bin/env python3
"""The savegame's run-length coding, in Python, byte for byte as the engine.

WHY THIS EXISTS. A savegame is the last and largest part of the ICARUS merge
(section 8 of claude/DF3-Icarus-Merge-Measured.md: 543 lines of Load and Save,
43 serialisation points that already agree one for one, and a container that
does not). Nothing outside the engine could read one, so every statement about
a savegame was a statement about C++ read by eye. This module is the first
third of a reader that can be pointed at a file.

The immediate errand is smaller and concrete: the four WL_ERROR lines in
ICARUS_Instance::Load - "outdated ICARUS version information" and three
siblings - have never been executed by any lane, because the bench never makes
a load fail. Making one fail means writing a savegame that is wrong in a
CHOSEN way, and that cannot be done by poking bytes: each chunk carries a
Com_BlockChecksum over its payload, so a poke reddens the checksum instead and
the fixture would prove the wrong thing.

MIRRORS code/qcommon/df3_rle.cpp EXACTLY, including the parts that look like
mistakes and are not:

  - a run is at most 127, because the count is a signed byte
  - a positive count is a run: count, then the byte
  - a negative count is a literal: -count bytes follow
  - a count of zero is invalid, in either direction
  - the encoder's literal gatherer looks TWO bytes back, which is why a pair
    of equal bytes stays inside a literal and a triple does not

`--check` differentially tests this against the engine's own object file; see
the header of that test for how to build the driver.
"""

RLE_MAX_RUN = 127


def rle_max_encoded_size(src_len):
    return 2 * src_len + 2


def rle_decode(src, dst_len):
    """Returns bytes of length dst_len, or None where the engine returns false."""
    at = 0
    out = bytearray()

    while len(out) < dst_len:
        if at >= len(src):
            return None

        count = src[at]
        at += 1
        if count > 127:
            count -= 256          # a signed byte

        if count == 0:
            return None

        if count > 0:
            run = count
            if at >= len(src):
                return None
            if run > dst_len - len(out):
                return None
            out += bytes([src[at]]) * run
            at += 1
        else:
            run = -count
            if run > len(src) - at:
                return None
            if run > dst_len - len(out):
                return None
            out += src[at:at + run]
            at += run

    return bytes(out)


def rle_encode(src):
    at = 0
    out = bytearray()
    n = len(src)

    while at < n:
        end = at + 1
        b = src[at]

        while end < n and (end - at) < RLE_MAX_RUN and src[end] == b:
            end += 1

        if (end - at) == 1:
            # The literal gatherer, transcribed rather than improved. The
            # two-bytes-back test is the reason a run of two is left inside a
            # literal: breaking out for it would cost the same two bytes and
            # start a new count.
            while (end < n and (end - at) < RLE_MAX_RUN
                   and (src[end] != src[end - 1]
                        or (end > 1 and src[end] != src[end - 2]))):
                end += 1

            while end > at + 1 and end < n and src[end] == src[end - 1]:
                end -= 1

            out.append((0 - (end - at)) & 0xFF)
            out += src[at:end]
        else:
            out.append(end - at)
            out.append(b)

        at = end

    return bytes(out)
