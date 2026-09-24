#!/usr/bin/env python3
"""Assert the Vulkan 1.3 feature baseline DF3 targets is actually available.

Runs against whatever driver the environment exposes. On CI that is lavapipe,
which was verified on 2026-08-08 to support the entire baseline plus the six
extendedDynamicState3 features needed to collapse the pipeline key.

Two reasons this exists:

  * A silent feature downgrade is exactly the failure mode the standards forbid
    (section 8.2). The upstream renderer disables PBR outright when
    maxBoundDescriptorSets < 11, without printing anything -- and lavapipe
    reports 8, so a software-rendering CI job would happily test the wrong path.
  * It documents, executably, what "Vulkan 1.3 baseline" means for this project.

Usage:
    tools/ci/check_vulkan_baseline.py [--allow-missing name,name]
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def desc_count() -> int:
    """VK_DESC_COUNT as the renderer builds it: the USE_VK_PBR branch of
    global.h, which the C++ and the shaders both include.

    Read rather than written down (FIX-04). This check said 11 for weeks after
    the layout had come down to six sets, so a device reporting eight - Intel's
    integrated parts, MoltenVK - was noted as unable to run a path it runs.
    """
    path = os.path.join(ROOT, "assets", "shaders", "glsl", "global.h")
    with open(path, encoding="utf-8") as handle:
        text = handle.read()
    match = re.search(r"#ifdef USE_VK_PBR.*?#define VK_DESC_COUNT\s+(\d+)", text, re.S)
    if not match:
        raise SystemExit("%s: no VK_DESC_COUNT under USE_VK_PBR" % path)
    return int(match.group(1))

# Core Vulkan 1.3 features the engine relies on unconditionally.
REQUIRED_FEATURES = [
    "dynamicRendering",
    "synchronization2",
    "timelineSemaphore",
    "descriptorIndexing",
    "runtimeDescriptorArray",
    "shaderSampledImageArrayNonUniformIndexing",
    "descriptorBindingPartiallyBound",
    "descriptorBindingVariableDescriptorCount",
    "maintenance4",
]

# Not core in 1.3. Detected at runtime, always with a static fallback, but we
# want CI to notice if the software driver stops providing them.
OPTIONAL_FEATURES = [
    "extendedDynamicState3ColorBlendEnable",
    "extendedDynamicState3ColorBlendEquation",
    "extendedDynamicState3ColorWriteMask",
    "extendedDynamicState3PolygonMode",
    "extendedDynamicState3RasterizationSamples",
    "extendedDynamicState3AlphaToCoverageEnable",
]

# Limits worth surfacing because the code has historically branched on them.
INTERESTING_LIMITS = [
    "maxBoundDescriptorSets",
    "maxPerStageDescriptorSampledImages",
    "maxDescriptorSetSampledImages",
]


def dump() -> str:
    if shutil.which("vulkaninfo") is None:
        print("vulkaninfo not found; install vulkan-tools", file=sys.stderr)
        raise SystemExit(2)
    proc = subprocess.run(["vulkaninfo"], capture_output=True, text=True)
    if proc.returncode != 0 and not proc.stdout:
        print(proc.stderr, file=sys.stderr)
        raise SystemExit(2)
    return proc.stdout


def find(text: str, name: str) -> str | None:
    """Return the value reported for a feature or limit, if any."""
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped.startswith(name):
            continue
        rest = stripped[len(name):].lstrip()
        if rest.startswith("="):
            return rest[1:].strip()
    return None


def main(argv: list[str]) -> int:
    allow: set[str] = set()
    for arg in argv[1:]:
        if arg.startswith("--allow-missing"):
            _, _, value = arg.partition("=")
            allow.update(v.strip() for v in value.split(",") if v.strip())

    text = dump()

    device = find(text, "deviceName") or "<unknown>"
    api = find(text, "apiVersion") or "<unknown>"
    print(f"device : {device}")
    print(f"api    : {api}\n")

    missing: list[str] = []

    print("required (Vulkan 1.3 core):")
    for name in REQUIRED_FEATURES:
        value = find(text, name)
        ok = value is not None and value.lower().startswith("true")
        print(f"  {'OK  ' if ok else 'MISS'}  {name} = {value}")
        if not ok and name not in allow:
            missing.append(name)

    print("\noptional (runtime-detected, static fallback exists):")
    for name in OPTIONAL_FEATURES:
        value = find(text, name)
        ok = value is not None and value.lower().startswith("true")
        print(f"  {'OK  ' if ok else '--  '}  {name} = {value}")

    print("\nlimits:")
    for name in INTERESTING_LIMITS:
        print(f"  {name} = {find(text, name)}")

    sets = find(text, "maxBoundDescriptorSets")
    need = desc_count()
    if sets is not None and sets.isdigit() and int(sets) < need:
        print(
            f"\nnote: maxBoundDescriptorSets = {sets} (< {need}, VK_DESC_COUNT). Upstream rd-vulkan would "
            "silently fall back to useFastLight here and disable PBR without a message. "
            "DF3 has no such fallback since BND-02: it refuses the device by name, "
            "until bindless (BND-04) lifts the limit."
        )

    if missing:
        print(f"\nFAILED: {len(missing)} required feature(s) missing: {', '.join(missing)}")
        return 1

    print("\nOK: Vulkan 1.3 baseline satisfied")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
