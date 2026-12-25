#!/usr/bin/env python3
"""Automated SP campaign sweep for Star Trek: Voyager - Elite Force (EF1-02).

Loads all 68 migrated EF1 SP .dfw maps (running on EF2 fgame rails with
transpiled Morpheus scripts and data/ef2 shared asset fallback) through
df3.x86_64 --null-gpu in batches.
"""

import argparse
import os
import subprocess
import sys


def main() -> int:
    ap = argparse.ArgumentParser(description="Run EF1 Voyager SP campaign sweep.")
    ap.add_argument("--bin", default="/home/ivan/eliteforcebuild/df3.x86_64")
    ap.add_argument("--basepath", default="/home/ivan/eliteforce")
    ap.add_argument("--batch-size", type=int, default=10)
    ap.add_argument("--wait-frames", type=int, default=15)
    ap.add_argument("--timeout", type=int, default=55)
    args = ap.parse_args()

    level_dir = os.path.join(args.basepath, "data", "ef1", "level")
    maps = []
    for root, _, files in os.walk(level_dir):
        for fn in files:
            if fn.endswith(".dfw"):
                rel = os.path.relpath(os.path.join(root, fn), level_dir)
                maps.append(rel[:-4].replace("\\", "/"))
    maps.sort()
    if not maps:
        print(f"ERROR: no .dfw maps found in {level_dir}", file=sys.stderr)
        return 2

    env = dict(os.environ, SDL_AUDIODRIVER="dummy")
    passed = []
    failed = []

    for i in range(0, len(maps), args.batch_size):
        chunk = maps[i : i + args.batch_size]
        cmd = [
            args.bin,
            "--null-gpu",
            "+set", "fs_basepath", args.basepath,
            "+set", "com_game", "ef1",
        ]
        for m in chunk:
            cmd += ["+map", m, "+wait", str(args.wait_frames)]
        cmd += ["+quit"]

        ok_maps = set()
        rc = -1
        try:
            r = subprocess.run(
                cmd, env=env, capture_output=True, text=True, timeout=args.timeout
            )
            rc = r.returncode
            out = r.stdout + "\n" + r.stderr
            for line in out.splitlines():
                if "EF2 map '" in line and "' live:" in line:
                    name = line.split("EF2 map '", 1)[1].split("' live:", 1)[0]
                    ok_maps.add(name)
        except subprocess.TimeoutExpired:
            rc = -9

        if rc == 0 and len(ok_maps) == len(chunk):
            passed.extend(chunk)
            print(f"BATCH {i // args.batch_size + 1}: PASS ({len(chunk)}/{len(chunk)}) [{chunk[0]} .. {chunk[-1]}]")
            continue

        for m in chunk:
            one = [
                args.bin,
                "--null-gpu",
                "+set", "fs_basepath", args.basepath,
                "+set", "com_game", "ef1",
                "+map", m, "+wait", str(args.wait_frames), "+quit",
            ]
            try:
                r1 = subprocess.run(one, env=env, capture_output=True, text=True, timeout=20)
                o1 = r1.stdout + "\n" + r1.stderr
                if r1.returncode == 0 and f"EF2 map '{m}' live:" in o1:
                    passed.append(m)
                else:
                    errs = [l for l in o1.splitlines() if "error" in l.lower() or "fail" in l.lower()][-3:]
                    failed.append((m, r1.returncode, errs))
                    print(f"  FAIL {m} (rc={r1.returncode}): {errs}")
            except subprocess.TimeoutExpired:
                failed.append((m, -9, ["timeout"]))
                print(f"  TIMEOUT {m}")

    print(f"EF1 SP CAMPAIGN SWEEP: {len(passed)}/{len(maps)} PASSED, {len(failed)} FAILED")
    return 0 if not failed else 1


if __name__ == "__main__":
    sys.exit(main())
