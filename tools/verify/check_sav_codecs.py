#!/usr/bin/env python3
"""Differential test: the Python savegame codecs against the engine's own code.

Both halves of this are transcriptions of C++ that nothing outside the engine
could previously read, and a transcription checked by re-reading it is not
checked at all. So this builds the engine's df3_rle.cpp and md4.cpp into two
tiny drivers and compares, byte for byte, on hundreds of shaped and random
inputs.

IT HAS BEEN SEEN TO FAIL, which is the only reason it counts as a check. On
its first run it found that Com_BlockChecksum of a ZERO-LENGTH buffer is not
the checksum of MD4(""), because mdfour_update pads and compresses the tail
twice when n is zero. The Python said 0xC6F640B7 and the engine said
0x9868A6BF, on exactly one input out of three hundred. Reading the C++ had not
found it; running it did, immediately.

Usage:
    python3 tools/verify/check_sav_codecs.py [--quick]

Needs a C++ compiler. Builds into a temporary directory and cleans up.
"""

import os
import random
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)

import df3_rle
import df3_md4

RLE_DRIVER = r'''
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "df3_rle.h"
int main(int argc, char **argv)
{
    std::vector<unsigned char> in; unsigned char b[65536]; size_t n;
    while ((n = fread(b,1,sizeof(b),stdin)) > 0) in.insert(in.end(), b, b+n);
    if (argc > 1 && std::string(argv[1]) == "decode") {
        std::vector<unsigned char> out((size_t)atol(argv[2]));
        if (!RLE_Decode(in.data(), in.size(), out.data(), out.size())) return 2;
        fwrite(out.data(), 1, out.size(), stdout); return 0;
    }
    std::vector<unsigned char> out(RLE_MaxEncodedSize(in.size()));
    size_t w = RLE_Encode(in.data(), in.size(), out.data(), out.size());
    fwrite(out.data(), 1, w, stdout); return 0;
}
'''

MD4_DRIVER = r'''
#include <cstdio>
#include <cstdint>
#include <vector>
uint32_t Com_BlockChecksum( const void *buffer, int length );
int main()
{
    std::vector<unsigned char> in; unsigned char b[65536]; size_t n;
    while ((n = fread(b,1,sizeof(b),stdin)) > 0) in.insert(in.end(), b, b+n);
    printf("%u\n", (unsigned)Com_BlockChecksum(in.data(), (int)in.size()));
    return 0;
}
'''


def build(tmp):
    cxx = os.environ.get('CXX', 'g++')
    inc = ['-I', ROOT, '-I', os.path.join(ROOT, 'code'),
           '-I', os.path.join(ROOT, 'shared'),
           '-I', os.path.join(ROOT, 'code', 'qcommon')]

    rle_src = os.path.join(tmp, 'rle_driver.cpp')
    open(rle_src, 'w').write(RLE_DRIVER)
    rle_bin = os.path.join(tmp, 'rle')
    subprocess.run([cxx, '-O2', '-std=c++17'] + inc + ['-o', rle_bin, rle_src,
                    os.path.join(ROOT, 'code', 'qcommon', 'df3_rle.cpp')], check=True)

    md4_src = os.path.join(tmp, 'md4_driver.cpp')
    open(md4_src, 'w').write(MD4_DRIVER)
    md4_bin = os.path.join(tmp, 'md4')
    subprocess.run([cxx, '-O2', '-std=c++17', '-DARCH_STRING="x86_64"'] + inc +
                   ['-o', md4_bin, md4_src,
                    os.path.join(ROOT, 'code', 'qcommon', 'md4.cpp')], check=True)
    return rle_bin, md4_bin


def corpus(quick):
    random.seed(20260906)
    cases = [b'', b'a', b'aa', b'aaa', b'ab', b'abc', b'aabb', b'aaabbbc',
             b'a' * 127, b'a' * 128, b'a' * 129, b'a' * 300,
             bytes(range(256)), bytes(range(256)) * 3,
             b'\x00' * 500, b'\xff' * 500,
             b'\x00' * 55, b'\x00' * 56, b'\x00' * 57,
             b'\x00' * 63, b'\x00' * 64, b'\x00' * 65,
             bytes(range(127)) + b'z' * 200 + bytes(range(127))]
    n = 60 if quick else 400
    for _ in range(n):
        cases.append(bytes(random.getrandbits(8) for _ in range(random.randint(0, 400))))
    for _ in range(n):
        b = bytearray()
        target = random.randint(0, 600)
        while len(b) < target:
            if random.random() < 0.6:
                b += bytes([random.getrandbits(8)]) * random.randint(1, 200)
            else:
                b += bytes(random.getrandbits(8) for _ in range(random.randint(1, 40)))
        cases.append(bytes(b))
    return cases


def main():
    quick = '--quick' in sys.argv
    failures = 0

    with tempfile.TemporaryDirectory() as tmp:
        try:
            rle_bin, md4_bin = build(tmp)
        except (subprocess.CalledProcessError, FileNotFoundError) as exc:
            print('cannot build the engine drivers, so nothing was compared: %s' % exc)
            return 1

        cases = corpus(quick)

        for c in cases:
            mine = df3_rle.rle_encode(c)
            theirs = subprocess.run([rle_bin], input=c,
                                    capture_output=True, check=True).stdout
            if mine != theirs:
                failures += 1
                if failures == 1:
                    print('RLE ENCODE DIFFERS on %d byte(s)' % len(c))
                    print('  python: %s' % mine[:64].hex())
                    print('  engine: %s' % theirs[:64].hex())

            if df3_rle.rle_decode(theirs, len(c)) != c:
                failures += 1
                print('the python decoder could not read the engine\'s own '
                      'encoding of %d byte(s)' % len(c))

            if c:
                r = subprocess.run([rle_bin, 'decode', str(len(c))], input=mine,
                                   capture_output=True)
                if r.returncode != 0 or r.stdout != c:
                    failures += 1
                    print('the engine could not read the python encoding of '
                          '%d byte(s)' % len(c))

            k = int(subprocess.run([md4_bin], input=c,
                                   capture_output=True, check=True).stdout.strip())
            if df3_md4.block_checksum(c) != k:
                failures += 1
                if failures == 1:
                    print('CHECKSUM DIFFERS on %d byte(s): python %#x, engine %#x'
                          % (len(c), df3_md4.block_checksum(c), k))

        # The malformed inputs the decoder is required to refuse. Each one is a
        # shape df3_rle.cpp names in a comment as having been read out of
        # bounds by the version this replaced.
        refusals = [
            (b'\x00\x41', 4, 'a zero count'),
            (b'\x7f', 127, 'a run count with no byte behind it'),
            (b'\x7f\x41', 3, 'a run longer than the room left'),
            (b'\x81\x41', 8, 'a literal longer than the source'),
            (b'', 1, 'an empty stream that has not filled the output'),
        ]
        for src, want, what in refusals:
            if df3_rle.rle_decode(src, want) is not None:
                failures += 1
                print('the python decoder accepted %s' % what)

        # RFC 1320, so that a broken transcription cannot agree with a broken
        # engine and call it a day.
        for text, digest in (
                (b'abc', 'a448017aaf21d8525fc10ae87aa6729d'),
                (b'message digest', 'd9130a8164549fe818874806e1c7014b'),
                (b'abcdefghijklmnopqrstuvwxyz', 'd79e1c308aa5bbcdeea8ed63df412da9')):
            if df3_md4.mdfour(text).hex() != digest:
                failures += 1
                print('RFC 1320 vector failed for %r' % text)

        print('savegame codecs: %d case(s), %d refusal(s), 3 published '
              'vector(s), %d failure(s)' % (len(cases), len(refusals), failures))

    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
