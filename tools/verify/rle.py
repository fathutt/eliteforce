#!/usr/bin/env python3
"""The savegame's run-length coding, in Python, byte for byte as the engine."""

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
