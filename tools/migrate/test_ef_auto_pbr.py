#!/usr/bin/env python3
"""Unit tests for LGT-01 heuristic auto-PBR DFM patcher."""

import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import ef_auto_pbr as pbr


def main():
    sample_metal = (
        "@version 2\n@kind dfm\nmaterial {\n  surface: metalsteps\n"
        "  stage0 {\n    map: $lightmap\n    rgb: identity\n  }\n"
        "  stage1 {\n    map: textures/borg/floor7\n    blend: dst_color zero\n  }\n"
        "  stage2 {\n    map: textures/detail/metalsmooth\n    detail: yes\n  }\n"
        "}\n"
    )
    out, mod, cat = pbr.patch_dfm_text(sample_metal, "borg/floor7.dfm")
    assert mod and cat == "hull_metal", (mod, cat)
    assert "roughness: 0.38" in out
    assert "specular_reflectance: 0.16" in out
    # Lightmap and detail stages must stay untouched; idempotency must hold.
    assert out.count("roughness:") == 1
    out2, mod2, _ = pbr.patch_dfm_text(out, "borg/floor7.dfm")
    assert not mod2 and out2 == out

    sample_lcars = (
        "@version 2\n@kind dfm\nmaterial {\n"
        "  stage0 {\n    map: textures/enterprise/lcars_bridge\n  }\n}\n"
    )
    out_l, mod_l, cat_l = pbr.patch_dfm_text(sample_lcars, "enterprise/lcars_bridge.dfm")
    assert mod_l and cat_l == "lcars_console"
    assert "roughness: 0.22" in out_l and "glow: yes" in out_l

    # Utility shaders (sky/caulk/common) must be left untouched.
    out_u, mod_u, cat_u = pbr.patch_dfm_text(sample_lcars, "common/caulk.dfm")
    assert not mod_u and cat_u == "utility"

    print("test_ef_auto_pbr: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
