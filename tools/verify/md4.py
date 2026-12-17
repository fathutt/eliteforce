#!/usr/bin/env python3
"""Com_BlockChecksum, in Python, as THIS engine computes it - which is not
quite MD4, and the difference is the reason this file exists rather than a
call to hashlib."""

import struct

_MASK = 0xFFFFFFFF

_IV = (0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476)


def _rotl(x, n):
    x &= _MASK
    return ((x << n) | (x >> (32 - n))) & _MASK


def _F(x, y, z): return (x & y) | (~x & z)
def _G(x, y, z): return (x & y) | (x & z) | (y & z)
def _H(x, y, z): return x ^ y ^ z


def _compress(state, block):
    """One 64-byte block through mdfour64, returning the new state."""
    a, b, c, d = state
    X = struct.unpack('<16I', block)
    aa, bb, cc, dd = a, b, c, d

    for i in range(0, 16, 4):
        a = _rotl(a + _F(b, c, d) + X[i], 3)
        d = _rotl(d + _F(a, b, c) + X[i + 1], 7)
        c = _rotl(c + _F(d, a, b) + X[i + 2], 11)
        b = _rotl(b + _F(c, d, a) + X[i + 3], 19)

    for i in range(4):
        a = _rotl(a + _G(b, c, d) + X[i] + 0x5A827999, 3)
        d = _rotl(d + _G(a, b, c) + X[i + 4] + 0x5A827999, 5)
        c = _rotl(c + _G(d, a, b) + X[i + 8] + 0x5A827999, 9)
        b = _rotl(b + _G(c, d, a) + X[i + 12] + 0x5A827999, 13)

    for i in (0, 2, 1, 3):
        a = _rotl(a + _H(b, c, d) + X[i] + 0x6ED9EBA1, 3)
        d = _rotl(d + _H(a, b, c) + X[i + 8] + 0x6ED9EBA1, 9)
        c = _rotl(c + _H(d, a, b) + X[i + 4] + 0x6ED9EBA1, 11)
        b = _rotl(b + _H(c, d, a) + X[i + 12] + 0x6ED9EBA1, 15)

    return ((a + aa) & _MASK, (b + bb) & _MASK,
            (c + cc) & _MASK, (d + dd) & _MASK)


def _tail(state, chunk, total_n):
    """mdfour_tail: pad `chunk` (under 64 bytes) and compress it."""
    buf = bytearray(128)
    buf[:len(chunk)] = chunk
    buf[len(chunk)] = 0x80

    b = (total_n * 8) & _MASK          # 32 bits, per copy4 - see the header

    if len(chunk) <= 55:
        struct.pack_into('<I', buf, 56, b)
        return _compress(state, bytes(buf[:64]))

    struct.pack_into('<I', buf, 120, b)
    state = _compress(state, bytes(buf[:64]))
    return _compress(state, bytes(buf[64:128]))


def mdfour(data):
    """The engine's mdfour, double tail on empty and all."""
    state = _IV
    total_n = 0
    at = 0

    if len(data) == 0:
        # Line 168 of md4.cpp. The fall-through below then does it again.
        state = _tail(state, b'', total_n)

    while len(data) - at >= 64:
        state = _compress(state, data[at:at + 64])
        at += 64
        total_n += 64

    rest = data[at:]
    total_n += len(rest)
    state = _tail(state, rest, total_n)

    return struct.pack('<4I', *state)


def block_checksum(data):
    """Com_BlockChecksum: the digest read back as four words, XORed."""
    w = struct.unpack('<4I', mdfour(data))
    return (w[0] ^ w[1] ^ w[2] ^ w[3]) & _MASK
