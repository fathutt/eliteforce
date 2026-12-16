#!/usr/bin/env python3
"""Cross-platform GLSL -> SPIR-V build for the Vulkan renderer.

Replaces shaders/tools/compile_threaded.cpp, which was Windows-only (windows.h,
_beginthreadex, _findfirst), lived outside CMake, shelled out to a separate
glslangValidator process per shader, and emitted a 61.7 MB C file that was
committed to git.

What changes:

  * permutations are declared in shaders/shaders.json, not in nested C++ loops;
  * compilation goes through glslc with -MD, so CMake tracks #include edges by
    itself and a change to global.h rebuilds exactly what depends on it;
  * output is one shaders.pak, built at build time and never committed
    (standards 9.3);
  * modules are looked up by name hash at runtime and created lazily, instead of
    572 vkCreateShaderModule calls at startup.

Subcommands:

    plan   emit the variant list as a CMake-includable file
    build  compile everything directly (no CMake needed; useful for iteration)
    pack   assemble compiled .spv files into shaders.pak
    list   print the variants a manifest expands to

Formatting of the pak is documented in vk_shader_pak.h.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

PAK_MAGIC = b"DFSP"
PAK_VERSION = 2
PAK_PROFILE = b"DF3\x01"

STAGE_NAMES = {"vert": "vertex", "frag": "fragment", "geom": "geometry", "comp": "compute"}


# ---------------------------------------------------------------------------
# manifest expansion
# ---------------------------------------------------------------------------

@dataclass
class Variant:
    name: str
    source: str
    stage: str
    defines: list[str] = field(default_factory=list)
    slot: str | None = None

    @property
    def spv(self) -> str:
        return f"{self.name}.spv"


_SAFE_EXPR = re.compile(r"^[A-Za-z0-9_.\s!=<>()+\-*/%&|]*$")


def eval_guard(expr: str, indices: dict[str, int]) -> bool:
    """Evaluate a 'when'/'condition' guard against the indices chosen so far.

    Deliberately restricted: names look like 'tx.index', operators are plain
    arithmetic and comparison. No attribute access, no calls, no builtins.
    """
    if not _SAFE_EXPR.match(expr):
        raise ValueError(f"unsafe guard expression: {expr!r}")
    scope = {f"{axis}_index": value for axis, value in indices.items()}
    normalised = re.sub(r"\b([A-Za-z_][A-Za-z0-9_]*)\.index\b", r"\1_index", expr)
    return bool(eval(normalised, {"__builtins__": {}}, scope))  # noqa: S307 - guarded above


def substitute(template: str, ids: dict[str, str], indices: dict[str, int]) -> str:
    out = template
    for axis, value in ids.items():
        out = out.replace("{" + axis + "}", value)
    for axis, value in indices.items():
        out = out.replace("{" + axis + ".index}", str(value))
    if "{" in out:
        raise ValueError(f"unresolved placeholder in {template!r} -> {out!r}")
    return out


def expand_program(program: dict, axes: dict) -> list[Variant]:
    """Expand one manifest entry into concrete variants."""
    source = program["source"]
    stage = program["stage"]

    product = program.get("product")
    if not product:
        # The slot belongs to the variant whether or not the program has axes.
        # It used to be read only inside the product expansion below, so a
        # single-variant program that declared one had it silently dropped: the
        # module was compiled, went into the pak, and never reached the
        # vk.shaders field that names it. What that looks like from the outside
        # is a pipeline created with VK_NULL_HANDLE for both stages - the
        # validation layer says "module is not a valid VkShaderModule" and the
        # surface simply does not draw.
        return [Variant(program["name"], source, stage,
                        list(program.get("defines", [])),
                        program.get("slot"))]

    variants: list[Variant] = []

    def recurse(depth: int, ids: dict[str, str], indices: dict[str, int], defines: list[str]) -> None:
        if depth == len(product):
            prog_guard = program.get("when")
            if prog_guard and not eval_guard(prog_guard, indices):
                return
            name = substitute(program["name"], ids, indices)
            slot = substitute(program["slot"], ids, indices) if program.get("slot") else None
            extra = list(program.get("defines", []))
            for rule in program.get("extra_defines_when", []):
                if eval_guard(rule["condition"], indices):
                    extra += rule["defines"]
            variants.append(Variant(name, source, stage, defines + extra, slot))
            return

        axis = product[depth]
        for index, option in enumerate(axes[axis]):
            guard = option.get("when")
            if guard and not eval_guard(guard, indices):
                continue
            option_defines = [substitute(d, ids, indices) for d in option.get("defines", [])]
            recurse(
                depth + 1,
                {**ids, axis: option["id"]},
                {**indices, axis: index},
                defines + option_defines,
            )

    recurse(0, {}, {}, [])

    # A program that names a slot has to produce variants that carry it.
    #
    # Losing it is not an error anywhere downstream: the module still compiles,
    # still goes into the pak, and the only sign is a vk.shaders field left at
    # VK_NULL_HANDLE and a pipeline that fails to create at draw time. That is
    # what happened the first time a single-variant program declared one, and it
    # cost a run to find - so it is asserted here, where it is one line.
    if program.get("slot") and any(v.slot is None for v in variants):
        raise ValueError(f"program {program['name']!r} declares a slot but "
                         f"produced variants without one")

    return variants


def load_manifest(path: Path) -> tuple[dict, list[Variant]]:
    manifest = json.loads(path.read_text(encoding="utf-8"))
    axes = manifest["axes"]

    variants: list[Variant] = []
    seen: dict[str, Variant] = {}
    for program in manifest["programs"]:
        for variant in expand_program(program, axes):
            if variant.name in seen:
                raise SystemExit(f"duplicate variant name: {variant.name}")
            seen[variant.name] = variant
            variants.append(variant)

    # single-variant shaders, discovered by extension
    standalone = manifest.get("standalone", {})
    glsl_dir = path.parent / "glsl"
    for suffix, stage in standalone.get("extensions", {}).items():
        for src in sorted(glsl_dir.glob(f"*{suffix}")):
            # The "_spv" suffix matches the identifiers the old generated C
            # used, so the hand-written binding lines in vk_shaders.cpp keep
            # working verbatim. Minimising the diff of a mechanical change is
            # worth more here than tidier names.
            name = f"{src.stem}_{stage}_spv"
            if name in seen:
                continue
            variant = Variant(name, src.name, stage)
            seen[name] = variant
            variants.append(variant)

    return manifest, variants


# ---------------------------------------------------------------------------
# name hashing - must match vk_shader_pak.h exactly
# ---------------------------------------------------------------------------

def name_hash(name: str) -> int:
    """FNV-1a, 64 bit."""
    h = 0xCBF29CE484222325
    for byte in name.encode("ascii"):
        h ^= byte
        h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


# ---------------------------------------------------------------------------
# subcommands
# ---------------------------------------------------------------------------

def cmd_list(args: argparse.Namespace) -> int:
    _, variants = load_manifest(Path(args.manifest))
    by_source: dict[str, int] = {}
    for v in variants:
        by_source[v.source] = by_source.get(v.source, 0) + 1
        if args.verbose:
            print(f"{v.name:60s} {v.stage:5s} {v.source:26s} {' '.join(v.defines)}")
    for source, count in sorted(by_source.items(), key=lambda kv: -kv[1]):
        print(f"{count:5d}  {source}")
    print(f"{len(variants):5d}  TOTAL")
    return 0


def cmd_plan(args: argparse.Namespace) -> int:
    """Emit the variant list for CMake to turn into custom commands."""
    manifest_path = Path(args.manifest)
    manifest, variants = load_manifest(manifest_path)

    lines = [
        "# Generated by tools/shadergen/shadergen.py -- do not edit.",
        f"set(DF3_SHADER_TARGET_ENV \"{manifest.get('glsl_version', 'vulkan1.3')}\")",
        f"set(DF3_SHADER_COUNT {len(variants)})",
        "set(DF3_SHADER_VARIANTS",
    ]
    for v in variants:
        # Defines are comma-joined and "-" stands for none: CMake drops a
        # trailing empty element when splitting, so an empty field would make
        # the record arity vary.
        defines = ",".join(v.defines) if v.defines else "-"
        lines.append(f'    "{v.name}|{v.source}|{v.stage}|{defines}"')
    lines.append(")")

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"planned {len(variants)} variant(s) -> {out}")
    return 0


def compile_one(
    compiler: str, glsl_dir: Path, out_dir: Path, target_env: str, variant: Variant, optimise: bool
) -> tuple[Variant, int, str]:
    src = glsl_dir / variant.source
    dst = out_dir / variant.spv
    dep = dst.with_suffix(".spv.d")
    cmd = [
        compiler,
        f"--target-env={target_env}",
        f"-fshader-stage={STAGE_NAMES[variant.stage]}",
        "-I", str(glsl_dir),
        "-MD", "-MF", str(dep),
        "-o", str(dst),
    ]
    if optimise:
        cmd.append("-O")
    cmd += [f"-D{d}" for d in variant.defines]
    cmd.append(str(src))
    proc = subprocess.run(cmd, capture_output=True, text=True)
    return variant, proc.returncode, (proc.stderr or proc.stdout)


def build_digest(manifest_path: Path, glsl_dir: Path, compiler: str, args) -> str:
    """One hash over everything that can change the output of a build.

    Every source file, the manifest, this script, the compiler's own version
    string and the flags that reach glslc. Coarse on purpose: a per-variant
    dependency graph is what the CMake build already has through glslc -MD, and
    a second, subtler copy of it here would be a second thing to get wrong. What
    this is for is the other kind of caller - a bench that builds the same 1230
    variants from an unchanged tree fifty times in one run.

    Hashing beats timestamps here because a checkout, a branch switch or a
    restored sandbox all rewrite mtimes without changing a byte of GLSL, and
    every one of those happens in this project regularly.
    """
    h = hashlib.sha256()
    h.update(b"shadergen-cache-1\n")
    for path in sorted(glsl_dir.rglob("*")) + [manifest_path, Path(__file__)]:
        if not path.is_file():
            continue
        h.update(str(path.relative_to(path.anchor)).encode("utf-8", "replace"))
        h.update(path.read_bytes())
    try:
        version = subprocess.run([compiler, "--version"], capture_output=True,
                                 text=True).stdout
    except OSError:
        version = ""
    h.update(version.encode("utf-8", "replace"))
    h.update(("%s|%s" % (args.no_optimise, args.manifest)).encode("utf-8"))
    return h.hexdigest()


def cmd_build(args: argparse.Namespace) -> int:
    manifest_path = Path(args.manifest)
    manifest, variants = load_manifest(manifest_path)
    glsl_dir = manifest_path.parent / "glsl"
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    compiler = args.compiler or shutil.which("glslc")
    if compiler is None:
        print("glslc not found; install the Vulkan SDK or shaderc", file=sys.stderr)
        return 2

    # Already compiled from exactly these inputs? Then say so and stop.
    #
    # The stamp is written only after every variant has succeeded, so a build
    # that failed half way through leaves no stamp and the next one starts over.
    # --force ignores it, which is what to reach for if this is ever suspected
    # of handing back something stale.
    stamp = out_dir / ".shadergen-stamp"
    digest = build_digest(manifest_path, glsl_dir, compiler, args)
    if not getattr(args, "force", False) and stamp.is_file():
        want = len(variants)
        have = len(list(out_dir.glob("*.spv")))
        if stamp.read_text().strip() == digest and have >= want:
            print("%d variant(s) already compiled from these sources" % want)
            return 0

    target_env = manifest.get("glsl_version", "vulkan1.3")
    failures: list[tuple[Variant, str]] = []

    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = [
            pool.submit(compile_one, compiler, glsl_dir, out_dir, target_env, v, not args.no_optimise)
            for v in variants
        ]
        for done, future in enumerate(concurrent.futures.as_completed(futures), start=1):
            variant, code, message = future.result()
            if code != 0:
                failures.append((variant, message))
            if args.verbose or code != 0:
                status = "ok  " if code == 0 else "FAIL"
                print(f"[{done}/{len(variants)}] {status} {variant.name}")
                if code != 0:
                    print(message.rstrip())

    total = sum(f.stat().st_size for f in out_dir.glob("*.spv"))
    print(f"\ncompiled {len(variants) - len(failures)}/{len(variants)} variant(s), "
          f"{total / 1024:.0f} KiB of SPIR-V")
    if failures:
        print(f"FAILED: {len(failures)} variant(s)")
        for variant, message in failures[:10]:
            print(f"  {variant.name}: {message.splitlines()[0] if message else 'unknown error'}")
        # No stamp: a partial output must not be mistaken for a complete one.
        stamp.unlink(missing_ok=True)
        return 1
    stamp.write_text(digest + "\n")
    return 0


def cmd_selftest(args: argparse.Namespace) -> int:
    """The build cache hits when it should and misses when it must.

    A cache that wrongly hits hands a bench yesterday's shaders and every
    picture it takes is a picture of the wrong renderer - which is the one
    failure that would not announce itself, because everything still passes.
    So both directions are asserted, and the miss is provoked by changing a
    source rather than by deleting the stamp: deleting the stamp tests the
    stamp, not the hash.

    Compiles nothing. It exercises the digest, which is the part that decides.
    """
    manifest_path = Path(args.manifest)
    manifest, variants = load_manifest(manifest_path)
    glsl_dir = manifest_path.parent / "glsl"
    compiler = args.compiler or shutil.which("glslc") or "glslc"

    orig_sources = sorted(p for p in glsl_dir.rglob("*") if p.is_file())
    if not orig_sources:
        print("no GLSL sources under %s" % glsl_dir, file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="shadergen-selftest-") as tmp:
        tmp_root = Path(tmp)
        tmp_manifest = tmp_root / manifest_path.name
        tmp_glsl = tmp_root / "glsl"
        shutil.copy2(manifest_path, tmp_manifest)
        shutil.copytree(glsl_dir, tmp_glsl)

        class Flags:
            no_optimise = False
            manifest = str(tmp_manifest)

        first = build_digest(tmp_manifest, tmp_glsl, compiler, Flags)
        again = build_digest(tmp_manifest, tmp_glsl, compiler, Flags)
        if first != again:
            print("the digest of an unchanged tree changed between two readings",
                  file=sys.stderr)
            return 1

        sources = sorted(p for p in tmp_glsl.rglob("*") if p.is_file())
        victim = sources[0]
        original = victim.read_bytes()
        victim.write_bytes(original + b"\n// selftest\n")
        changed = build_digest(tmp_manifest, tmp_glsl, compiler, Flags)
        victim.write_bytes(original)
        if changed == first:
            print("a changed %s did not change the digest - the cache would have "
                  "served stale SPIR-V" % victim.name, file=sys.stderr)
            return 1

        restored = build_digest(tmp_manifest, tmp_glsl, compiler, Flags)
        if restored != first:
            print("the digest did not come back after the source was restored",
                  file=sys.stderr)
            return 1

        class OtherFlags(Flags):
            no_optimise = True

        if build_digest(tmp_manifest, tmp_glsl, compiler, OtherFlags) == first:
            print("--no-optimise did not change the digest, so a build with "
                  "different flags would be served from the same cache",
                  file=sys.stderr)
            return 1

    print("shadergen cache: %d source(s), %d variant(s); the digest holds "
          "still, moves on a source change, moves on a flag change"
          % (len(orig_sources), len(variants)))
    return 0


def cmd_verify(args: argparse.Namespace) -> int:
    """Check that the manifest and the renderer agree on every variant name.

    A name the renderer asks for and the manifest does not build is a fatal
    error at startup; a variant the manifest builds and nobody asks for is dead
    weight in the pak. Both are cheap to detect here and expensive to notice at
    runtime, so this runs in CI.
    """
    _, variants = load_manifest(Path(args.manifest))
    available = {v.name for v in variants}

    source = Path(args.source).read_text(encoding="utf-8")
    source = re.sub(r"^\s*#\s*define\s+(?:SHADER_MODULE|LOAD_NAMED)\b.*(?:\\\n.*)*", "", source, flags=re.M)
    used = set(re.findall(r"SHADER_MODULE\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)", source))
    used |= set(re.findall(r"LOAD_NAMED\(\s*[^,]+,\s*([A-Za-z_][A-Za-z0-9_]*)\s*,", source))
    used |= {v.name for v in variants if v.slot}

    missing = sorted(used - available)
    unused = sorted(available - used)

    print(f"referenced by the renderer : {len(used)}")
    print(f"produced by the manifest   : {len(available)}")

    if missing:
        print(f"\nFAILED: {len(missing)} referenced variant(s) are not built:")
        for name in missing[:20]:
            print(f"  {name}")
        return 1

    if unused:
        print(f"\n{len(unused)} variant(s) built but never referenced:")
        for name in unused[:20]:
            print(f"  {name}")
        if args.strict:
            return 1

    print("\nOK: manifest and renderer agree")
    return 0


def cmd_bind(args: argparse.Namespace) -> int:
    """Emit the slot -> variant-name table the renderer walks at startup.

    Upstream generated shader_binding.c, ~1400 lines of assignments into the
    multidimensional vk.shaders arrays, alongside the 61.7 MB blob array. Only
    the mapping is generated now; the bytes come from the pak.
    """
    _, variants = load_manifest(Path(args.manifest))
    bound = [v for v in variants if v.slot]

    lines = [
        "// Generated by tools/shadergen/shadergen.py -- do not edit.",
        "// DF3_SHADER_SLOT(slot expression, variant name)",
        "",
    ]
    for v in bound:
        lines.append(f'DF3_SHADER_SLOT(vk.shaders.{v.slot}, "{v.name}")')

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"bound {len(bound)} slot(s) -> {out}")
    return 0


def cmd_pack(args: argparse.Namespace) -> int:
    """Assemble .spv files into a single pak. Layout is described in vk_shader_pak.h."""
    manifest_path = Path(args.manifest)
    _, variants = load_manifest(manifest_path)
    spv_dir = Path(args.spv_dir)

    entries: list[tuple[int, str, bytes]] = []
    missing: list[str] = []
    for variant in variants:
        blob_path = spv_dir / variant.spv
        if not blob_path.is_file():
            missing.append(variant.name)
            continue
        entries.append((name_hash(variant.name), variant.name, blob_path.read_bytes()))

    if missing:
        print(f"FAILED: {len(missing)} variant(s) not compiled, e.g. {missing[:3]}", file=sys.stderr)
        return 1

    entries.sort(key=lambda e: e[0])
    for i in range(1, len(entries)):
        if entries[i][0] == entries[i - 1][0]:
            print(f"FAILED: hash collision between {entries[i - 1][1]!r} and {entries[i][1]!r}",
                  file=sys.stderr)
            return 1

    header = struct.calcsize("<4sII4s")
    table = struct.calcsize("<QII") * len(entries)
    offset = header + table

    table_bytes = bytearray()
    blob_bytes = bytearray()
    for h, _name, blob in entries:
        padded = (len(blob) + 3) & ~3
        table_bytes += struct.pack("<QII", h, offset + len(blob_bytes), len(blob))
        blob_bytes += blob + b"\0" * (padded - len(blob))

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("wb") as fh:
        fh.write(struct.pack("<4sII4s", PAK_MAGIC, PAK_VERSION, len(entries), PAK_PROFILE))
        fh.write(table_bytes)
        fh.write(blob_bytes)

    size = out.stat().st_size
    print(f"packed {len(entries)} module(s), {size / 1024:.0f} KiB -> {out}")
    print(f"(the C array this replaces was 61.7 MB of source and 1.9 M lines)")
    return 0


def main(argv: list[str]) -> int:
    here = Path(__file__).resolve().parents[2]
    default_manifest = here / "assets" / "shaders" / "shaders.json"

    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--manifest", default=str(default_manifest))
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("list", help="print expanded variants")
    p.add_argument("-v", "--verbose", action="store_true")
    p.set_defaults(func=cmd_list)

    p = sub.add_parser("plan", help="emit CMake variant list")
    p.add_argument("--out", required=True)
    p.set_defaults(func=cmd_plan)

    p = sub.add_parser("build", help="compile all variants")
    p.add_argument("--out", required=True)
    p.add_argument("--compiler", default=None)
    p.add_argument("-j", "--jobs", type=int, default=0)
    p.add_argument("--no-optimise", action="store_true")
    p.add_argument("--force", action="store_true",
                   help="compile even when the output is already up to date")
    p.add_argument("-v", "--verbose", action="store_true")
    p.set_defaults(func=cmd_build)

    p = sub.add_parser("selftest", help="check the build cache decides correctly")
    p.add_argument("--compiler", default=None)
    p.set_defaults(func=cmd_selftest)

    p = sub.add_parser("verify", help="check manifest against renderer usage")
    p.add_argument("--source", default="src/render/vulkan/vk_shaders.cpp")
    p.add_argument("--strict", action="store_true", help="also fail on unused variants")
    p.set_defaults(func=cmd_verify)

    p = sub.add_parser("bind", help="emit the slot table")
    p.add_argument("--out", required=True)
    p.set_defaults(func=cmd_bind)

    p = sub.add_parser("pack", help="assemble shaders.pak")
    p.add_argument("--spv-dir", required=True)
    p.add_argument("--out", required=True)
    p.set_defaults(func=cmd_pack)

    args = parser.parse_args(argv[1:])
    if getattr(args, "jobs", 0) == 0:
        import os
        args.jobs = max(1, (os.cpu_count() or 2))
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
