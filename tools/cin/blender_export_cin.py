#!/usr/bin/env python3
"""
CIN-03: Export Blender camera and spacecraft flight paths to Hazard Engine
real-time 3D space_cin (.dfscript) format.

Usage inside Blender:
  1. Name ship meshes/empties with prefix "ship_" (e.g. "ship_enterprise").
     Optional custom properties on each ship object:
       - "dfo_model": VFS path (e.g. "model/vehicle/enterprise.dfo")
       - "target_radius": float (default 100.0)
       - "auto_bank": bool/int (default 1)
       - "thrusters": bool/int (default 1)
  2. Run from Blender Scripting tab or CLI:
       blender -b scene.blend -P tools/cin/blender_export_cin.py -- \
         --out data/ef2/cinematics/space_battle.dfscript --step 6

GPLv2-only (Hazard Engine).
"""

import argparse
import math
import sys


def vec3_str(v):
    return f"({v[0]:.2f}, {v[1]:.2f}, {v[2]:.2f})"


def export_space_cin_from_samples(
    scene_id,
    duration_ms,
    cam_keys,
    actors,
    skydome="model/sky/neb1-stardome.dfo",
    sky_radius=4000.0,
):
    lines = [
        "@version 1",
        "@kind data",
        "",
        f"# Exported by tools/cin/blender_export_cin.py (CIN-03)",
        "cinematic {",
        f"\tid: {scene_id}",
        f'\ttitle: "{scene_id}"',
        f"\tduration_ms: {int(duration_ms)}",
        f"\tskydome: {skydome}",
        f"\tsky_radius: {sky_radius:.1f}",
        "\tcamera_drift_deg: 0.12",
        "\tcamera_spline: yes",
        "",
    ]

    for idx, ck in enumerate(cam_keys):
        lines.append(f"\tcamera_key_{idx} {{")
        lines.append(f"\t\tat_ms: {int(ck['at_ms'])}")
        lines.append(f"\t\tpos: {vec3_str(ck['pos'])}")
        lines.append(f"\t\tlook_at: {vec3_str(ck['look_at'])}")
        lines.append(f"\t\tfov: {ck['fov']:.1f}")
        if ck.get("cut"):
            lines.append("\t\tcut: yes")
        lines.append("\t}")

    lines.append("")
    for idx, act in enumerate(actors):
        lines.append(f"\tactor_{idx} {{")
        lines.append(f"\t\tid: {act['id']}")
        lines.append(f"\t\tmodel: {act['model']}")
        lines.append(f"\t\tstart_ms: {int(act['start_ms'])}")
        lines.append(f"\t\tend_ms: {int(act['end_ms'])}")
        lines.append(f"\t\ttarget_radius: {act.get('target_radius', 100.0):.1f}")
        if act.get("auto_bank", True):
            lines.append("\t\tauto_bank: yes")
        if act.get("thrusters", True):
            lines.append("\t\tthrusters: yes")
        for pidx, pk in enumerate(act["path"]):
            lines.append(f"\t\tpath_{pidx} {{")
            lines.append(f"\t\t\tat_ms: {int(pk['at_ms'])}")
            lines.append(f"\t\t\tpos: {vec3_str(pk['pos'])}")
            lines.append(f"\t\t\troll_deg: {pk.get('roll_deg', 0.0):.2f}")
            lines.append(f"\t\t\tthrottle: {pk.get('throttle', 1.0):.2f}")
            lines.append("\t\t}")
        lines.append("\t}")

    lines.append("}")
    lines.append("")
    return "\n".join(lines)


def export_active_blender_scene(out_path, scene_id, step_frames, unit_scale):
    import bpy
    from mathutils import Vector

    sc = bpy.context.scene
    fps = sc.render.fps / max(sc.render.fps_base, 1e-6)
    f_start = sc.frame_start
    f_end = max(sc.frame_end, f_start + 1)
    duration_ms = int(round(((f_end - f_start) / fps) * 1000.0))

    cam_obj = sc.camera
    if cam_obj is None:
        raise RuntimeError("No active camera in Blender scene")

    frames = list(range(f_start, f_end + 1, max(1, step_frames)))
    if frames[-1] != f_end:
        frames.append(f_end)

    ship_objs = [o for o in sc.objects if o.name.lower().startswith("ship_")]
    cam_keys = []
    actor_paths = {o.name: [] for o in ship_objs}

    for f in frames:
        sc.frame_set(f)
        at_ms = int(round(((f - f_start) / fps) * 1000.0))

        cm = cam_obj.matrix_world
        c_pos = cm.translation * unit_scale
        c_fwd = (cm.to_3x3() @ Vector((0.0, 0.0, -1.0))).normalized()
        c_look = c_pos + c_fwd * (200.0 * unit_scale)
        fov_deg = math.degrees(cam_obj.data.angle_x)
        cam_keys.append({
            "at_ms": at_ms,
            "pos": (c_pos.x, c_pos.y, c_pos.z),
            "look_at": (c_look.x, c_look.y, c_look.z),
            "fov": max(20.0, min(110.0, fov_deg)),
        })

        for so in ship_objs:
            sm = so.matrix_world
            s_pos = sm.translation * unit_scale
            eul = sm.to_euler("XYZ")
            actor_paths[so.name].append({
                "at_ms": at_ms,
                "pos": (s_pos.x, s_pos.y, s_pos.z),
                "roll_deg": math.degrees(eul.x),
                "throttle": float(so.get("throttle", 1.0)),
            })

    actors = []
    for so in ship_objs:
        aid = so.name[5:] if so.name.lower().startswith("ship_") else so.name
        actors.append({
            "id": aid.lower().replace(" ", "_"),
            "model": str(so.get("dfo_model", f"model/vehicle/{aid.lower()}.dfo")),
            "start_ms": 0,
            "end_ms": duration_ms,
            "target_radius": float(so.get("target_radius", 100.0)),
            "auto_bank": bool(so.get("auto_bank", 1)),
            "thrusters": bool(so.get("thrusters", 1)),
            "path": actor_paths[so.name],
        })

    body = export_space_cin_from_samples(scene_id, duration_ms, cam_keys, actors)
    with open(out_path, "w", encoding="ascii") as fp:
        fp.write(body)
    print(f"CIN-03: exported {len(cam_keys)} camera key(s), {len(actors)} ship(s) -> {out_path}")


def main(argv=None):
    if argv is None:
        argv = sys.argv[1:]
        if "--" in argv:
            argv = argv[argv.index("--") + 1:]

    ap = argparse.ArgumentParser(description="Export Blender scene to Hazard Engine space_cin .dfscript")
    ap.add_argument("--out", required=True, help="Output .dfscript path")
    ap.add_argument("--id", default="space_battle", help="Cinematic id")
    ap.add_argument("--step", type=int, default=6, help="Keyframe sampling step in frames")
    ap.add_argument("--scale", type=float, default=39.3701, help="Blender meters -> engine units scale")
    args = ap.parse_args(argv)
    export_active_blender_scene(args.out, args.id, args.step, args.scale)


if __name__ == "__main__":
    main()
