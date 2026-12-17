#!/usr/bin/env python3
"""Static check that all debug views match 1:1 across C++, GLSL, and bench (DBG-01).

Verifies that:
  1. debugViewNames[] in src/render/vulkan/tr_init.cpp (excluding index 0 "off")
  2. switch ( Var_RenderMode ) cases in assets/shaders/glsl/gen_frag.tmpl
  3. DF3_DEBUG_VIEWS in tools/verify/smoke_headless.sh
agree on the exact count, consecutive numbering 1..N, and names in order.

Usage:
    tools/ci/check_debugviews.py [root]
"""

from __future__ import annotations

import re
import sys
from pathlib import Path


def parse_cpp_names(path: Path) -> list[str]:
    text = path.read_text(encoding="utf-8", errors="replace")
    m = re.search(
        r"static\s+const\s+char\s*\*\s*debugViewNames\s*\[\s*\]\s*=\s*\{(.*?)\};",
        text,
        re.S,
    )
    if not m:
        raise RuntimeError(f"debugViewNames[] not found in {path}")
    names = re.findall(r'"([^"]+)"', m.group(1))
    if not names or names[0] != "off":
        raise RuntimeError(f"debugViewNames[0] must be 'off' in {path}, got {names[:1]}")
    return names[1:]


def parse_glsl_cases(path: Path) -> list[int]:
    text = path.read_text(encoding="utf-8", errors="replace")
    m = re.search(
        r"switch\s*\(\s*Var_RenderMode\s*\)\s*\{(.*?)\}",
        text,
        re.S,
    )
    if not m:
        raise RuntimeError(f"switch ( Var_RenderMode ) not found in {path}")
    return [int(x) for x in re.findall(r"\bcase\s+(\d+)\s*:", m.group(1))]


def parse_bench_names(path: Path) -> list[str]:
    text = path.read_text(encoding="utf-8", errors="replace")
    m = re.search(r'^DF3_DEBUG_VIEWS="([^"]+)"', text, re.M)
    if not m:
        raise RuntimeError(f'DF3_DEBUG_VIEWS="..." not found in {path}')
    return m.group(1).split()


def main() -> int:
    root = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    cpp_path = root / "src/render/vulkan/tr_init.cpp"
    glsl_path = root / "assets/shaders/glsl/gen_frag.tmpl"
    bench_path = root / "tools/verify/smoke_headless.sh"

    for p in (cpp_path, glsl_path, bench_path):
        if not p.is_file():
            print(f"error: missing required file {p}", file=sys.stderr)
            return 2

    cpp_names = parse_cpp_names(cpp_path)
    glsl_cases = parse_glsl_cases(glsl_path)
    bench_names = parse_bench_names(bench_path)

    expected_cases = list(range(1, len(cpp_names) + 1))
    errors: list[str] = []

    if len(cpp_names) < 10:
        errors.append(f"unexpectedly few debug views in tr_init.cpp: {len(cpp_names)}")
    if glsl_cases != expected_cases:
        errors.append(
            f"gen_frag.tmpl switch cases {glsl_cases} != expected 1..{len(cpp_names)}"
        )
    if bench_names != cpp_names:
        errors.append(
            f"smoke_headless.sh DF3_DEBUG_VIEWS ({len(bench_names)}) != tr_init.cpp debugViewNames ({len(cpp_names)})"
        )

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        return 1

    print(
        f"OK: {len(cpp_names)} debug views match 1:1 across tr_init.cpp, gen_frag.tmpl (1..{len(cpp_names)}), and smoke_headless.sh"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
