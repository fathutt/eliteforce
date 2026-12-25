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

    # Utility shaders (sky/caulk/common/black) must be left untouched and cleaned if dirty.
    out_u, mod_u, cat_u = pbr.patch_dfm_text(sample_lcars, "common/caulk.dfm")
    assert not mod_u and cat_u == "utility"
    dirty_black = (
        "@version 2\n@kind dfm\nmaterial {\n  stage0 {\n"
        "    map: textures/common/black\n    blend: one zero\n"
        "    roughness: 0.58\n    specular_reflectance: 0.05\n  }\n}\n"
    )
    clean_b, mod_b, cat_b = pbr.patch_dfm_text(dirty_black, "common/black.dfm")
    assert mod_b and cat_b == "utility" and "roughness:" not in clean_b

    # Translucent / additive forcefields must never carry roughness or specular_reflectance.
    dirty_ff = (
        "@version 2\n@kind dfm\nmaterial {\n  stage0 {\n"
        "    map: textures/shaderfx/forcefieldblue\n    blend: src_alpha one\n"
        "    alpha: oneminusdot 0.25 1.0\n    roughness: 0.38\n    specular_reflectance: 0.16\n  }\n}\n"
    )
    clean_ff, mod_ff, _ = pbr.patch_dfm_text(dirty_ff, "borg/ffblue.dfm")
    assert mod_ff and "roughness:" not in clean_ff and "specular_reflectance:" not in clean_ff

    # Multiplicative lightmap albedo on a light shader must not receive glow: yes.
    dirty_light = (
        "@version 2\n@kind dfm\nmaterial {\n"
        "  stage0 {\n    map: $lightmap\n  }\n"
        "  stage1 {\n    map: textures/borg/met_light5b\n    blend: dst_color zero\n    glow: yes\n  }\n}\n"
    )
    clean_l, mod_l2, _ = pbr.patch_dfm_text(dirty_light, "borg/met_light5b.dfm")
    assert mod_l2 and "glow: yes" not in clean_l and "roughness: 0.18" in clean_l

    print("test_ef_auto_pbr: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
