#!/usr/bin/env python3
"""
DF3 Canonical Humanoid Skeleton Generator (MDL-15).

Single-source-of-truth builder for the clean-slate 99-bone DF3 humanoid rig
(A-pose, Z-up, -Y forward in Blender -> +X forward / +Y left / +Z up in DF3,
37 facial bones, 30 finger bones, 6 limb twists, 2 weapon grip bones, 46 bolts).

Outputs under data/shared/model/players/df3_humanoid/:
  - skeleton_spec.json   (machine-readable 99-bone + 46-bolt + legacy retarget spec)
  - ragdoll.json         (15-body Jolt PHY-04 capsule/limit/mass config)
  - df3_humanoid.blend   (Blender 5.2 master file: armature + mannequin + 46 Empty bolts)
  - df3_humanoid.glb     (clean glTF 2.0 export with df3_gla + df3_canonical_axes)
  - model.dfo            (compiled .dfo 2.0 ready for DF3 engine)

Usage (from WSL):
  python3 tools/rig/build_df3_humanoid.py [--out-dir DIR] [--render-dir DIR]
"""

from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import subprocess
import sys
from pathlib import Path

DEFAULT_BLENDER = "/mnt/f/Program Files/Blender Foundation/Blender 5.2/blender.exe"
DEFAULT_STAGE_ROOT = "/mnt/f/df_remake/temp/df3/blender_work/df3_humanoid"
DEFAULT_CONVERT = "/home/ivan/df3build/release/df3convert"
METRES_PER_UNIT = 0.0254
SKELETON_PATH = "players/df3_humanoid/df3_humanoid"


def v_add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def v_sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def v_scale(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def v_lerp(a, b, t):
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t)


def v_dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def v_cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def v_norm(a):
    l = math.sqrt(v_dot(a, a))
    return (a[0] / l, a[1] / l, a[2] / l) if l > 1e-12 else (0.0, 0.0, 1.0)


def v_len(a):
    return math.sqrt(v_dot(a, a))


def mirror_x(v):
    return (-v[0], v[1], v[2])


def round3(v):
    return [round(v[0], 6), round(v[1], 6), round(v[2], 6)]


def build_canonical_spec() -> dict:
    """Build the complete 99-bone + 46-bolt canonical specification in Blender metres.

    Blender frame: +X left, -Y forward, +Z up; standing height 1.8288 m (72.0 u).
    """
    bones: list[dict] = []

    def add_bone(
        name: str,
        parent: str | None,
        head: tuple[float, float, float],
        tail: tuple[float, float, float],
        align_z: tuple[float, float, float],
        group: str,
        deform: bool = True,
        connected: bool = False,
        legacy_source: str | None = None,
    ):
        bones.append(
            {
                "name": name,
                "parent": parent,
                "head": round3(head),
                "tail": round3(tail),
                "align_z": round3(v_norm(align_z)),
                "group": group,
                "deform": deform,
                "connected": connected,
                "legacy_source": legacy_source,
            }
        )

    def add_lr(
        name_l: str,
        name_r: str,
        parent_l: str,
        parent_r: str,
        head_l: tuple[float, float, float],
        tail_l: tuple[float, float, float],
        align_z_l: tuple[float, float, float],
        group: str,
        deform: bool = True,
        connected: bool = False,
        legacy_l: str | None = None,
        legacy_r: str | None = None,
    ):
        add_bone(name_l, parent_l, head_l, tail_l, align_z_l, group, deform, connected, legacy_l)
        add_bone(
            name_r,
            parent_r,
            mirror_x(head_l),
            mirror_x(tail_l),
            mirror_x(align_z_l),
            group,
            deform,
            connected,
            legacy_r,
        )

    # 1. Root & Locomotion (3 bones) -- vertical tail (+Z) with align_z (-Y fwd)
    # gives exact identity quaternion (0, 0, 0, 1) in both glTF and DF3 space!
    add_bone("model_root", None, (0.0, 0.0, 0.0), (0.0, 0.0, 0.16), (0.0, -1.0, 0.0), "Root", deform=False, legacy_source="model_root")
    add_bone("Motion", "model_root", (0.0, 0.0, 0.0), (0.0, 0.0, 0.12), (0.0, -1.0, 0.0), "Root", deform=False, legacy_source="Motion")
    add_bone("Hips", "Motion", (0.0, 0.0, 0.975), (0.0, 0.0, 1.075), (0.0, -1.0, 0.0), "Body", legacy_source="Hips")

    # 2. Spine, Neck & Head (5 bones)
    add_bone("Spine", "Hips", (0.0, 0.0, 1.075), (0.0, -0.005, 1.215), (0.0, -1.0, 0.0), "Body", connected=True, legacy_source="Spine")
    add_bone("Spine1", "Spine", (0.0, -0.005, 1.215), (0.0, 0.005, 1.365), (0.0, -1.0, 0.0), "Body", connected=True, legacy_source="Spine1")
    add_bone("Spine2", "Spine1", (0.0, 0.005, 1.365), (0.0, 0.005, 1.525), (0.0, -1.0, 0.0), "Body", connected=True, legacy_source="Spine2")
    add_bone("Neck", "Spine2", (0.0, 0.005, 1.525), (0.0, 0.000, 1.625), (0.0, -1.0, 0.0), "Body", connected=True, legacy_source="Neck")
    add_bone("Head", "Neck", (0.0, 0.000, 1.625), (0.0, 0.000, 1.829), (0.0, -1.0, 0.0), "Body", connected=True, legacy_source="Head")

    # 3. Facial Rig (37 bones under FaceRoot -> Head)
    add_bone("FaceRoot", "Head", (0.0, -0.020, 1.685), (0.0, -0.060, 1.685), (0.0, 0.0, 1.0), "Face", deform=False, legacy_source="face")
    add_bone("Jaw", "FaceRoot", (0.0, -0.022, 1.662), (0.0, -0.098, 1.608), (0.0, 0.0, 1.0), "Face", legacy_source="Jaw")
    add_bone("Chin", "Jaw", (0.0, -0.092, 1.608), (0.0, -0.115, 1.604), (0.0, 0.0, 1.0), "Face")
    add_bone("Tongue1", "Jaw", (0.0, -0.052, 1.636), (0.0, -0.076, 1.635), (0.0, 0.0, 1.0), "Face")
    add_bone("Tongue2", "Tongue1", (0.0, -0.076, 1.635), (0.0, -0.095, 1.634), (0.0, 0.0, 1.0), "Face", connected=True)

    # Eyes & Eyelids (6)
    add_lr("Eye_L", "Eye_R", "FaceRoot", "FaceRoot", (0.033, -0.078, 1.700), (0.033, -0.105, 1.700), (0.0, 0.0, 1.0), "Face", legacy_l="LeftEye", legacy_r="RightEye")
    add_lr("EyelidUpper_L", "EyelidUpper_R", "FaceRoot", "FaceRoot", (0.033, -0.080, 1.704), (0.033, -0.104, 1.709), (0.0, 0.0, 1.0), "Face")
    add_lr("EyelidLower_L", "EyelidLower_R", "FaceRoot", "FaceRoot", (0.033, -0.080, 1.696), (0.033, -0.104, 1.691), (0.0, 0.0, 1.0), "Face")

    # Brows (6)
    add_lr("BrowInner_L", "BrowInner_R", "FaceRoot", "FaceRoot", (0.016, -0.098, 1.720), (0.016, -0.114, 1.723), (0.0, 0.0, 1.0), "Face")
    add_lr("BrowMid_L", "BrowMid_R", "FaceRoot", "FaceRoot", (0.036, -0.096, 1.724), (0.036, -0.112, 1.727), (0.0, 0.0, 1.0), "Face")
    add_lr("BrowOuter_L", "BrowOuter_R", "FaceRoot", "FaceRoot", (0.054, -0.088, 1.720), (0.054, -0.103, 1.722), (0.0, 0.0, 1.0), "Face")

    # Nose & Cheeks (8)
    add_bone("NoseBridge", "FaceRoot", (0.0, -0.098, 1.704), (0.0, -0.115, 1.696), (0.0, 0.0, 1.0), "Face")
    add_bone("NoseTip", "FaceRoot", (0.0, -0.108, 1.676), (0.0, -0.125, 1.674), (0.0, 0.0, 1.0), "Face")
    add_lr("Nostril_L", "Nostril_R", "FaceRoot", "FaceRoot", (0.014, -0.104, 1.672), (0.018, -0.116, 1.672), (0.0, 0.0, 1.0), "Face")
    add_lr("CheekUpper_L", "CheekUpper_R", "FaceRoot", "FaceRoot", (0.048, -0.088, 1.682), (0.054, -0.103, 1.682), (0.0, 0.0, 1.0), "Face")
    add_lr("CheekLower_L", "CheekLower_R", "FaceRoot", "FaceRoot", (0.046, -0.084, 1.652), (0.052, -0.098, 1.650), (0.0, 0.0, 1.0), "Face")

    # Lips & Mouth Ring (12: 5 upper + 2 corners under FaceRoot, 5 lower under Jaw)
    add_bone("LipUpperCenter", "FaceRoot", (0.0, -0.098, 1.653), (0.0, -0.113, 1.653), (0.0, 0.0, 1.0), "Face")
    add_lr("LipUpperInner_L", "LipUpperInner_R", "FaceRoot", "FaceRoot", (0.012, -0.097, 1.653), (0.013, -0.112, 1.653), (0.0, 0.0, 1.0), "Face")
    add_lr("LipUpperOuter_L", "LipUpperOuter_R", "FaceRoot", "FaceRoot", (0.023, -0.094, 1.651), (0.025, -0.108, 1.651), (0.0, 0.0, 1.0), "Face")
    add_lr("LipCorner_L", "LipCorner_R", "FaceRoot", "FaceRoot", (0.031, -0.089, 1.648), (0.035, -0.102, 1.648), (0.0, 0.0, 1.0), "Face")
    add_bone("LipLowerCenter", "Jaw", (0.0, -0.097, 1.643), (0.0, -0.112, 1.643), (0.0, 0.0, 1.0), "Face")
    add_lr("LipLowerInner_L", "LipLowerInner_R", "Jaw", "Jaw", (0.012, -0.096, 1.643), (0.013, -0.111, 1.643), (0.0, 0.0, 1.0), "Face")
    add_lr("LipLowerOuter_L", "LipLowerOuter_R", "Jaw", "Jaw", (0.023, -0.093, 1.645), (0.025, -0.107, 1.645), (0.0, 0.0, 1.0), "Face")

    # 4 & 5. Arms, Twists, Hands, Weapons & 5 Fingers (A-pose: 40 deg below horizontal)
    a_rad = math.radians(40.0)
    sh_head_l = (0.035, -0.008, 1.475)
    arm_head_l = (0.185, 0.012, 1.488)
    arm_len = 0.305
    fore_len = 0.265
    hand_len = 0.090

    # Upper arm slightly back at elbow for natural 3 deg elbow bend (IK pole)
    elbow_l = (
        arm_head_l[0] + arm_len * math.cos(a_rad),
        arm_head_l[1] + 0.020,
        arm_head_l[2] - arm_len * math.sin(a_rad),
    )
    wrist_l = (
        elbow_l[0] + fore_len * math.cos(a_rad),
        elbow_l[1] - 0.024,
        elbow_l[2] - fore_len * math.sin(a_rad),
    )
    arm_dir_l = v_norm(v_sub(elbow_l, arm_head_l))
    fore_dir_l = v_norm(v_sub(wrist_l, elbow_l))
    hand_end_l = v_add(wrist_l, v_scale(fore_dir_l, hand_len))

    # Hand orthonormal frame on Left side (+X outward/down along arm, -Y forward/thumb):
    # cross(fore_dir_l, h_fwd_l) points inward/down (-X, 0, -Z) into the palm.
    h_fwd_l = v_norm((0.0, -1.0, 0.0))
    h_palm_l = v_norm(v_cross(fore_dir_l, h_fwd_l))  # inward/down toward palm & thigh
    h_back_l = v_scale(h_palm_l, -1.0)               # outward/up from back of hand
    h_fwd_l = v_norm(v_cross(h_palm_l, fore_dir_l))  # forward toward thumb (-Y)

    arm_z_l = (0.0, 1.0, 0.0)  # elbow bends toward -Y (forward), so +Z back (+Y) is clean flexion normal

    add_lr("LeftShoulder", "RightShoulder", "Spine2", "Spine2", sh_head_l, arm_head_l, (0.0, -1.0, 0.0), "Body", legacy_l="LeftShoulder", legacy_r="RightShoulder")
    add_lr("LeftArm", "RightArm", "LeftShoulder", "RightShoulder", arm_head_l, elbow_l, arm_z_l, "Body", connected=True, legacy_l="LeftArm", legacy_r="RightArm")
    add_lr("LeftArmTwist", "RightArmTwist", "LeftArm", "RightArm", v_lerp(arm_head_l, elbow_l, 0.5), elbow_l, arm_z_l, "Twists", legacy_l="lhumerusX", legacy_r="rhumerusX")
    add_lr("LeftForeArm", "RightForeArm", "LeftArm", "RightArm", elbow_l, wrist_l, arm_z_l, "Body", connected=True, legacy_l="LeftForeArm", legacy_r="RightForeArm")
    add_lr("LeftForeArmTwist", "RightForeArmTwist", "LeftForeArm", "RightForeArm", v_lerp(elbow_l, wrist_l, 0.5), wrist_l, arm_z_l, "Twists", legacy_l="lradiusX", legacy_r="rradiusX")
    add_lr("LeftHand", "RightHand", "LeftForeArm", "RightForeArm", wrist_l, hand_end_l, h_back_l, "Body", connected=True, legacy_l="LeftHand", legacy_r="RightHand")

    # Dedicated WeaponHand grip bones (oriented forward -Y in Blender -> +X in DF3)
    grip_pos_l = v_add(v_add(wrist_l, v_scale(fore_dir_l, 0.068)), v_scale(h_palm_l, 0.024))
    grip_tail_l = v_add(grip_pos_l, (0.0, -0.060, 0.0))
    add_lr("WeaponHand_L", "WeaponHand_R", "LeftHand", "RightHand", grip_pos_l, grip_tail_l, (0.0, 0.0, 1.0), "Weapons", deform=False, legacy_l="lhang_tag_bone", legacy_r="rhang_tag_bone")

    # 5 Fingers x 3 Phalanges (Left + mirrored Right = 30 bones)
    def add_finger(fname: str, base_off, base_dir, seg_lens, curl_degs):
        p0 = v_add(
            v_add(v_add(wrist_l, v_scale(fore_dir_l, base_off[0])), v_scale(h_fwd_l, base_off[1])),
            v_scale(h_palm_l, base_off[2]),
        )
        cur_dir = v_norm(base_dir)
        cur_p = p0
        for idx, (slen, cdeg) in enumerate(zip(seg_lens, curl_degs), start=1):
            if idx > 1:
                # Curl toward palm normal
                cr = math.radians(cdeg)
                cur_dir = v_norm(v_add(v_scale(cur_dir, math.cos(cr)), v_scale(h_palm_l, math.sin(cr))))
            nxt_p = v_add(cur_p, v_scale(cur_dir, slen))
            par_l = "LeftHand" if idx == 1 else f"LeftHand{fname}{idx - 1}"
            par_r = "RightHand" if idx == 1 else f"RightHand{fname}{idx - 1}"
            add_lr(
                f"LeftHand{fname}{idx}",
                f"RightHand{fname}{idx}",
                par_l,
                par_r,
                cur_p,
                nxt_p,
                h_back_l,
                "Fingers",
                connected=(idx > 1),
                legacy_l=f"LeftHand{fname}{idx}",
                legacy_r=f"RightHand{fname}{idx}",
            )
            cur_p = nxt_p

    # Thumb: angled forward (-Y) and slightly toward palm
    thumb_dir_l = v_norm(v_add(v_add(v_scale(fore_dir_l, 0.62), v_scale(h_fwd_l, 0.74)), v_scale(h_palm_l, 0.26)))
    add_finger("Thumb", (0.028, 0.028, 0.012), thumb_dir_l, (0.036, 0.028, 0.022), (0.0, 12.0, 14.0))
    add_finger("Index", (0.088, 0.026, 0.002), v_add(fore_dir_l, v_scale(h_fwd_l, 0.06)), (0.038, 0.024, 0.018), (0.0, 10.0, 14.0))
    add_finger("Middle", (0.092, 0.006, 0.000), fore_dir_l, (0.042, 0.027, 0.019), (0.0, 10.0, 14.0))
    add_finger("Ring", (0.088, -0.014, 0.002), v_add(fore_dir_l, v_scale(h_fwd_l, -0.04)), (0.039, 0.025, 0.018), (0.0, 12.0, 14.0))
    add_finger("Pinky", (0.080, -0.032, 0.005), v_add(fore_dir_l, v_scale(h_fwd_l, -0.10)), (0.031, 0.019, 0.016), (0.0, 12.0, 16.0))

    # 6 & 7. Legs (5 bones per side = 10 bones)
    hip_l = (0.096, 0.000, 0.945)
    knee_l = (0.096, -0.015, 0.505)
    ankle_l = (0.096, 0.005, 0.090)
    ball_l = (0.096, -0.135, 0.025)
    toe_l = (0.096, -0.215, 0.018)

    add_lr("LeftUpLeg", "RightUpLeg", "Hips", "Hips", hip_l, knee_l, (0.0, -1.0, 0.0), "Body", legacy_l="LeftUpLeg", legacy_r="RightUpLeg")
    add_lr("LeftUpLegTwist", "RightUpLegTwist", "LeftUpLeg", "RightUpLeg", v_lerp(hip_l, knee_l, 0.5), knee_l, (0.0, -1.0, 0.0), "Twists", legacy_l="lfemurX", legacy_r="rfemurX")
    add_lr("LeftLeg", "RightLeg", "LeftUpLeg", "RightUpLeg", knee_l, ankle_l, (0.0, -1.0, 0.0), "Body", connected=True, legacy_l="LeftLeg", legacy_r="RightLeg")
    add_lr("LeftFoot", "RightFoot", "LeftLeg", "RightLeg", ankle_l, ball_l, (0.0, 0.0, 1.0), "Body", connected=True, legacy_l="LeftFoot", legacy_r="RightFoot")
    add_lr("LeftToeBase", "RightToeBase", "LeftFoot", "RightFoot", ball_l, toe_l, (0.0, 0.0, 1.0), "Body", connected=True, legacy_l="LeftToeBase", legacy_r="RightToeBase")

    assert len(bones) == 99, f"Expected 99 bones, got {len(bones)}"

    # Build 46 canonical bolt sockets (world positions in Blender metres + parent bone)
    bolts: list[dict] = []

    def add_bolt(name: str, bone: str, pos: tuple[float, float, float]):
        bolts.append({"name": name, "bone": bone, "world_pos": round3(pos)})

    def add_bolt_lr(name_l: str, name_r: str, bone_l: str, bone_r: str, pos_l: tuple[float, float, float]):
        add_bolt(name_l, bone_l, pos_l)
        add_bolt(name_r, bone_r, mirror_x(pos_l))

    # Hands & arms
    add_bolt_lr("*l_hand", "*r_hand", "WeaponHand_L", "WeaponHand_R", grip_pos_l)
    add_bolt_lr("*l_hand_cap_l_arm", "*r_hand_cap_r_arm", "LeftForeArmTwist", "RightForeArmTwist", wrist_l)
    add_bolt_lr("*l_arm_cap_l_hand", "*r_arm_cap_r_hand", "LeftForeArmTwist", "RightForeArmTwist", wrist_l)
    add_bolt_lr("*l_arm_elbow", "*r_arm_elbow", "LeftArmTwist", "RightArmTwist", elbow_l)
    add_bolt_lr("*l_arm_cap_torso", "*r_arm_cap_torso", "LeftArm", "RightArm", arm_head_l)
    add_bolt_lr("*torso_cap_l_arm", "*torso_cap_r_arm", "LeftArm", "RightArm", arm_head_l)
    add_bolt_lr("*shldr_l", "*shldr_r", "LeftShoulder", "RightShoulder", (0.165, 0.005, 1.515))
    add_bolt_lr("*uchest_l", "*uchest_r", "LeftShoulder", "RightShoulder", (0.110, -0.105, 1.445))

    # Head & neck
    add_bolt("*head_eyes", "Head", (0.0, -0.105, 1.700))
    add_bolt("*head_front", "Head", (0.0, -0.118, 1.705))
    add_bolt("*head_back", "Head", (0.0, 0.108, 1.715))
    add_bolt("*head_left", "Head", (0.088, -0.005, 1.705))
    add_bolt("*head_right", "Head", (-0.088, -0.005, 1.705))
    add_bolt("*head_top", "Head", (0.0, 0.000, 1.829))
    add_bolt("*head_cap_torso", "Neck", (0.0, 0.000, 1.595))
    add_bolt("*torso_cap_head", "Neck", (0.0, 0.000, 1.575))

    # Torso & hips
    add_bolt("*back", "Spine2", (0.0, 0.125, 1.400))
    add_bolt("*chestg", "Spine1", (0.0, -0.125, 1.320))
    add_bolt_lr("*lchest_l", "*lchest_r", "Spine1", "Spine1", (0.105, -0.110, 1.290))
    add_bolt("*torso_cap_hips", "Spine1", (0.0, 0.000, 1.135))
    add_bolt("*hips_cap_torso", "Spine1", (0.0, 0.000, 1.115))
    add_bolt_lr("*hip_l", "*hip_r", "Hips", "Hips", (0.175, 0.000, 0.975))
    add_bolt_lr("*hip_fl", "*hip_fr", "Hips", "Hips", (0.130, -0.125, 0.975))
    add_bolt_lr("*hip_bl", "*hip_br", "Hips", "Hips", (0.130, 0.125, 0.975))

    # Legs & feet
    add_bolt_lr("*hips_cap_l_leg", "*hips_cap_r_leg", "LeftLeg", "RightLeg", (0.096, 0.000, 0.870))
    add_bolt_lr("*l_leg_cap_hips", "*r_leg_cap_hips", "LeftLeg", "RightLeg", (0.096, 0.000, 0.850))
    add_bolt_lr("*hips_l_knee", "*hips_r_knee", "LeftUpLegTwist", "RightUpLegTwist", knee_l)
    add_bolt_lr("*l_leg_calf", "*r_leg_calf", "LeftLeg", "RightLeg", (0.096, 0.025, 0.300))
    add_bolt_lr("*l_leg_foot", "*r_leg_foot", "LeftFoot", "RightFoot", (0.096, -0.065, 0.045))

    assert len(bolts) == 46, f"Expected 46 bolts, got {len(bolts)}"

    # Legacy _humanoid -> df3_humanoid mapping table for MDL-16 retargeter
    retarget_map = {b["legacy_source"]: b["name"] for b in bones if b["legacy_source"]}

    return {
        "schema_version": 1,
        "skeleton_name": SKELETON_PATH,
        "pose": "A-pose",
        "arm_angle_deg": 40.0,
        "standing_height_m": 1.8288,
        "standing_height_u": 72.0,
        "metres_per_unit": METRES_PER_UNIT,
        "axes_blender": {"forward": "-Y", "left": "+X", "up": "+Z"},
        "axes_df3": {"forward": "+X", "left": "+Y", "up": "+Z"},
        "canonical_axes_flag": True,
        "morph_target_chunk_reserved": "MRPH",
        "bone_count": len(bones),
        "bolt_count": len(bolts),
        "bones": bones,
        "bolts": bolts,
        "legacy_retarget_map": retarget_map,
    }


def build_ragdoll_spec() -> dict:
    """Canonical 15-body Jolt PHY-04 ragdoll definition (80 kg adult humanoid)."""
    bodies = [
        {"bone": "Hips", "parent": None, "mass_kg": 14.0, "radius_m": 0.145, "half_height_m": 0.060, "limits_deg": None},
        {"bone": "Spine", "parent": "Hips", "mass_kg": 10.0, "radius_m": 0.135, "half_height_m": 0.085, "limits_deg": {"normal": 25, "plane": 20, "twist_min": -25, "twist_max": 25}},
        {"bone": "Spine2", "parent": "Spine", "mass_kg": 14.0, "radius_m": 0.155, "half_height_m": 0.115, "limits_deg": {"normal": 25, "plane": 20, "twist_min": -30, "twist_max": 30}},
        {"bone": "Head", "parent": "Spine2", "mass_kg": 5.0, "radius_m": 0.105, "half_height_m": 0.045, "limits_deg": {"normal": 40, "plane": 35, "twist_min": -60, "twist_max": 60}},
        {"bone": "LeftArm", "parent": "Spine2", "mass_kg": 2.4, "radius_m": 0.055, "half_height_m": 0.110, "limits_deg": {"normal": 80, "plane": 70, "twist_min": -65, "twist_max": 65}},
        {"bone": "LeftForeArm", "parent": "LeftArm", "mass_kg": 1.6, "radius_m": 0.044, "half_height_m": 0.105, "limits_deg": {"normal": 70, "plane": 5, "twist_min": -70, "twist_max": 70}},
        {"bone": "LeftHand", "parent": "LeftForeArm", "mass_kg": 0.5, "radius_m": 0.036, "half_height_m": 0.040, "limits_deg": {"normal": 45, "plane": 25, "twist_min": -15, "twist_max": 15}},
        {"bone": "RightArm", "parent": "Spine2", "mass_kg": 2.4, "radius_m": 0.055, "half_height_m": 0.110, "limits_deg": {"normal": 80, "plane": 70, "twist_min": -65, "twist_max": 65}},
        {"bone": "RightForeArm", "parent": "RightArm", "mass_kg": 1.6, "radius_m": 0.044, "half_height_m": 0.105, "limits_deg": {"normal": 70, "plane": 5, "twist_min": -70, "twist_max": 70}},
        {"bone": "RightHand", "parent": "RightForeArm", "mass_kg": 0.5, "radius_m": 0.036, "half_height_m": 0.040, "limits_deg": {"normal": 45, "plane": 25, "twist_min": -15, "twist_max": 15}},
        {"bone": "LeftUpLeg", "parent": "Hips", "mass_kg": 8.0, "radius_m": 0.085, "half_height_m": 0.165, "limits_deg": {"normal": 65, "plane": 40, "twist_min": -35, "twist_max": 35}},
        {"bone": "LeftLeg", "parent": "LeftUpLeg", "mass_kg": 4.8, "radius_m": 0.062, "half_height_m": 0.165, "limits_deg": {"normal": 70, "plane": 5, "twist_min": -10, "twist_max": 10}},
        {"bone": "LeftFoot", "parent": "LeftLeg", "mass_kg": 1.2, "radius_m": 0.045, "half_height_m": 0.075, "limits_deg": {"normal": 35, "plane": 20, "twist_min": -15, "twist_max": 15}},
        {"bone": "RightUpLeg", "parent": "Hips", "mass_kg": 8.0, "radius_m": 0.085, "half_height_m": 0.165, "limits_deg": {"normal": 65, "plane": 40, "twist_min": -35, "twist_max": 35}},
        {"bone": "RightLeg", "parent": "RightUpLeg", "mass_kg": 4.8, "radius_m": 0.062, "half_height_m": 0.165, "limits_deg": {"normal": 70, "plane": 5, "twist_min": -10, "twist_max": 10}},
        {"bone": "RightFoot", "parent": "RightLeg", "mass_kg": 1.2, "radius_m": 0.045, "half_height_m": 0.075, "limits_deg": {"normal": 35, "plane": 20, "twist_min": -15, "twist_max": 15}},
    ]
    return {
        "schema_version": 1,
        "skeleton_name": SKELETON_PATH,
        "total_mass_kg": round(sum(b["mass_kg"] for b in bodies), 2),
        "body_count": len(bodies),
        "bodies": bodies,
        "disable_collision_pairs": [
            ["Hips", "LeftUpLeg"], ["Hips", "RightUpLeg"], ["LeftUpLeg", "RightUpLeg"],
            ["Spine2", "LeftArm"], ["Spine2", "RightArm"], ["Spine2", "Head"],
            ["Hips", "Spine"], ["Spine", "Spine2"],
        ],
    }


def wsl_to_win(path: Path) -> str:
    s = str(path.resolve())
    if s.startswith("/mnt/") and len(s) > 6 and s[6] == "/":
        drive = s[5].upper()
        rest = s[7:].replace("/", "\\")
        return f"{drive}:\\{rest}"
    return s


# ---------------------------------------------------------------------------
# Blender 5.2 inner builder (executed only when invoked inside blender.exe)

def run_inside_blender(spec_path: str, blend_out: str, glb_out: str, render_dir: str | None):
    import bpy
    import bmesh
    from mathutils import Matrix, Vector

    spec = json.loads(Path(spec_path).read_text(encoding="utf-8"))

    # Clean startup scene
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0

    # Create Armature
    arm_data = bpy.data.armatures.new("df3_humanoid_arm")
    arm_data.display_type = "OCTAHEDRAL"
    arm_obj = bpy.data.objects.new("df3_humanoid", arm_data)
    scene.collection.objects.link(arm_obj)
    bpy.context.view_layer.objects.active = arm_obj
    arm_obj.select_set(True)

    # Custom properties read by df3convert model
    arm_obj["df3_gla"] = spec["skeleton_name"]
    arm_obj["df3_canonical_axes"] = True

    # Bone collections for clean artist workflow
    col_names = ["Root", "Body", "Twists", "Fingers", "Face", "Weapons"]
    bcols = {}
    for cn in col_names:
        bcols[cn] = arm_data.collections.new(cn)

    bpy.ops.object.mode_set(mode="EDIT")
    eb_map = {}
    for bd in spec["bones"]:
        eb = arm_data.edit_bones.new(bd["name"])
        eb.head = Vector(bd["head"])
        eb.tail = Vector(bd["tail"])
        eb.align_roll(Vector(bd["align_z"]))
        eb.use_deform = bool(bd["deform"])
        if bd["parent"]:
            eb.parent = eb_map[bd["parent"]]
            eb.use_connect = bool(bd["connected"])
        eb_map[bd["name"]] = eb

    # Enforce exact X-mirror roll symmetry on paired bones
    bone_by_name = {bd["name"]: bd for bd in spec["bones"]}
    for bd in spec["bones"]:
        nm = bd["name"]
        r_nm = None
        if nm.startswith("Left"):
            r_nm = "Right" + nm[4:]
        elif nm.endswith("_L"):
            r_nm = nm[:-2] + "_R"
        if r_nm and r_nm in eb_map:
            eb_map[r_nm].roll = -eb_map[nm].roll

    bpy.ops.object.mode_set(mode="OBJECT")

    # Assign bone collections
    for bd in spec["bones"]:
        b = arm_data.bones[bd["name"]]
        bcols[bd["group"]].assign(b)

    # Create 46 clean Empty bolt sockets parented to bones
    bolt_col = bpy.data.collections.new("DF3_Bolts")
    scene.collection.children.link(bolt_col)
    for bld in spec["bolts"]:
        emp = bpy.data.objects.new(bld["name"], None)
        emp.empty_display_type = "ARROWS"
        emp.empty_display_size = 0.035
        bolt_col.objects.link(emp)
        emp.parent = arm_obj
        emp.parent_type = "BONE"
        emp.parent_bone = bld["bone"]
        # Place in world space with identity rotation (canonical DF3 axes)
        pbone = arm_obj.data.bones[bld["bone"]]
        bone_mat = arm_obj.matrix_world @ pbone.matrix_local
        # Blender BONE parenting offsets from bone TAIL along bone local Y
        tail_offset = Matrix.Translation((0.0, pbone.length, 0.0))
        parent_world = bone_mat @ tail_offset
        desired_world = Matrix.Translation(Vector(bld["world_pos"]))
        emp.matrix_parent_inverse = parent_world.inverted()
        emp.matrix_world = desired_world
        emp["df3_bolt"] = True

    # Build clean reference mannequin split into canonical dismemberment submeshes
    mat_body = bpy.data.materials.new("models/players/df3_humanoid/mannequin_body")
    mat_body.use_nodes = True
    bsdf = mat_body.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = (0.58, 0.62, 0.68, 1.0)
        bsdf.inputs["Roughness"].default_value = 0.55

    mat_face = bpy.data.materials.new("models/players/df3_humanoid/mannequin_head")
    mat_face.use_nodes = True
    bsdf_f = mat_face.node_tree.nodes.get("Principled BSDF")
    if bsdf_f:
        bsdf_f.inputs["Base Color"].default_value = (0.74, 0.64, 0.56, 1.0)
        bsdf_f.inputs["Roughness"].default_value = 0.50

    def add_capsule_bm(bm, p0: Vector, p1: Vector, r0: float, r1: float, segs: int = 12, rings: int = 4):
        axis = p1 - p0
        length = axis.length
        if length < 1e-5:
            return
        z_ax = axis.normalized()
        up_ref = Vector((0.0, 0.0, 1.0)) if abs(z_ax.z) < 0.92 else Vector((0.0, -1.0, 0.0))
        x_ax = up_ref.cross(z_ax).normalized()
        y_ax = z_ax.cross(x_ax).normalized()

        ring_verts = []
        # Bottom pole
        bot_pole = bm.verts.new(p0 - z_ax * (r0 * 0.65))
        for ri in range(rings + 1):
            t = ri / float(rings)
            center = p0.lerp(p1, t)
            rad = r0 + (r1 - r0) * t
            rv = []
            for si in range(segs):
                ang = (2.0 * math.pi * si) / segs
                pt = center + (x_ax * math.cos(ang) + y_ax * math.sin(ang)) * rad
                rv.append(bm.verts.new(pt))
            ring_verts.append(rv)
        top_pole = bm.verts.new(p1 + z_ax * (r1 * 0.65))

        for si in range(segs):
            nxt = (si + 1) % segs
            bm.faces.new((bot_pole, ring_verts[0][nxt], ring_verts[0][si]))
        for ri in range(rings):
            for si in range(segs):
                nxt = (si + 1) % segs
                bm.faces.new((ring_verts[ri][si], ring_verts[ri][nxt], ring_verts[ri + 1][nxt], ring_verts[ri + 1][si]))
        for si in range(segs):
            nxt = (si + 1) % segs
            bm.faces.new((ring_verts[-1][si], ring_verts[-1][nxt], top_pole))

    def bone_pts(bname: str):
        bd = bone_by_name[bname]
        return Vector(bd["head"]), Vector(bd["tail"])

    submesh_defs = [
        ("hips", mat_body, [("Hips", 0.145, 0.135)]),
        ("torso", mat_body, [
            ("Spine", 0.130, 0.135),
            ("Spine1", 0.138, 0.155),
            ("Spine2", 0.155, 0.115),
            ("Neck", 0.056, 0.052),
            ("LeftShoulder", 0.068, 0.064),
            ("RightShoulder", 0.068, 0.064),
        ]),
        ("head", mat_face, [("Head", 0.092, 0.088)]),
        ("l_arm", mat_body, [("LeftArm", 0.058, 0.048), ("LeftForeArm", 0.046, 0.036)]),
        ("r_arm", mat_body, [("RightArm", 0.058, 0.048), ("RightForeArm", 0.046, 0.036)]),
        ("l_hand", mat_body, [("LeftHand", 0.036, 0.032)] + [
            (f"LeftHand{f}{k}", 0.0095 - 0.0015 * k, 0.0085 - 0.0015 * k)
            for f in ("Thumb", "Index", "Middle", "Ring", "Pinky") for k in (1, 2, 3)
        ]),
        ("r_hand", mat_body, [("RightHand", 0.036, 0.032)] + [
            (f"RightHand{f}{k}", 0.0095 - 0.0015 * k, 0.0085 - 0.0015 * k)
            for f in ("Thumb", "Index", "Middle", "Ring", "Pinky") for k in (1, 2, 3)
        ]),
        ("l_leg", mat_body, [("LeftUpLeg", 0.088, 0.064), ("LeftLeg", 0.060, 0.044), ("LeftFoot", 0.044, 0.040), ("LeftToeBase", 0.036, 0.022)]),
        ("r_leg", mat_body, [("RightUpLeg", 0.088, 0.064), ("RightLeg", 0.060, 0.044), ("RightFoot", 0.044, 0.040), ("RightToeBase", 0.036, 0.022)]),
    ]

    mesh_col = bpy.data.collections.new("DF3_Mannequin")
    scene.collection.children.link(mesh_col)

    for sname, mat, segs in submesh_defs:
        bm = bmesh.new()
        uv_layer = bm.loops.layers.uv.new("UVMap")
        part_bone_ranges = []
        for bname, r0, r1 in segs:
            v_start = len(bm.verts)
            p0, p1 = bone_pts(bname)
            if sname == "head":
                # Smooth anatomical cranium ellipsoid centered in the Head span
                bmesh.ops.create_uvsphere(bm, u_segments=24, v_segments=16, radius=1.0)
                bm.verts.ensure_lookup_table()
                c = Vector((0.0, -0.005, 1.715))
                for v in bm.verts[v_start:]:
                    v.co = Vector((v.co.x * 0.086 + c.x, v.co.y * 0.104 + c.y, v.co.z * 0.114 + c.z))
            else:
                add_capsule_bm(bm, p0, p1, r0, r1, segs=12, rings=4)
            bm.verts.ensure_lookup_table()
            v_end = len(bm.verts)
            part_bone_ranges.append((bname, v_start, v_end))

        # Simple spherical/cylindrical UV projection for clean MikkTSpace tangents
        for face in bm.faces:
            for loop in face.loops:
                co = loop.vert.co
                u = (math.atan2(co.y, co.x) / (2.0 * math.pi)) + 0.5
                v = co.z / 1.8288
                loop[uv_layer].uv = (u, v)

        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        me = bpy.data.meshes.new(sname)
        bm.to_mesh(me)
        bm.free()
        me.materials.append(mat)
        for poly in me.polygons:
            poly.use_smooth = True

        obj = bpy.data.objects.new(sname, me)
        mesh_col.objects.link(obj)
        obj.parent = arm_obj
        mod = obj.modifiers.new("Armature", "ARMATURE")
        mod.object = arm_obj

        # Assign clean rigid/smooth vertex weights (max 4 influences)
        if sname == "head":
            # Weight head vertices smoothly across Head + nearby facial bones so facial rig is live
            vg_head = obj.vertex_groups.new(name="Head")
            face_deform = [bd for bd in spec["bones"] if bd["group"] == "Face" and bd["deform"]]
            face_vgs = {bd["name"]: obj.vertex_groups.new(name=bd["name"]) for bd in face_deform}
            for vi, vert in enumerate(me.vertices):
                co = vert.co
                if co.y < -0.045:
                    # Find closest facial bone within 0.032 m for smooth demo facial deformation
                    best_b = None
                    best_d = 0.032
                    for bd in face_deform:
                        mid = (Vector(bd["head"]) + Vector(bd["tail"])) * 0.5
                        d = (co - mid).length
                        if d < best_d:
                            best_d = d
                            best_b = bd["name"]
                    if best_b:
                        fw = max(0.0, min(0.75, 1.0 - best_d / 0.032))
                        face_vgs[best_b].add([vi], fw, "REPLACE")
                        vg_head.add([vi], 1.0 - fw, "REPLACE")
                    else:
                        vg_head.add([vi], 1.0, "REPLACE")
                else:
                    vg_head.add([vi], 1.0, "REPLACE")
        else:
            vgs = {}
            for bname, v_start, v_end in part_bone_ranges:
                if bname not in vgs:
                    vgs[bname] = obj.vertex_groups.new(name=bname)
                vgs[bname].add(list(range(v_start, v_end)), 1.0, "REPLACE")

    # Save master .blend
    bpy.ops.wm.save_as_mainfile(filepath=blend_out)

    # Export clean glTF 2.0 (.glb) with extras + skin + Empty bolts
    bpy.ops.export_scene.gltf(
        filepath=glb_out,
        export_format="GLB",
        export_yup=True,
        export_extras=True,
        export_skins=True,
        export_all_influences=False,
        export_def_bones=False,
        export_materials="EXPORT",
        export_tangents=False,
        export_animations=False,
    )

    # Optional orthographic visual verification renders
    if render_dir:
        os.makedirs(render_dir, exist_ok=True)
        scene.render.engine = "BLENDER_WORKBENCH"
        scene.render.resolution_x = 960
        scene.render.resolution_y = 960
        scene.render.image_settings.file_format = "PNG"
        scene.display.shading.light = "STUDIO"
        scene.display.shading.color_type = "MATERIAL"
        scene.display.shading.show_xray = False

        # Show bones as wireframe overlay in a bone-preview pass by rendering with armature visible
        cam_data = bpy.data.cameras.new("Cam")
        cam_obj = bpy.data.objects.new("Cam", cam_data)
        scene.collection.objects.link(cam_obj)
        scene.camera = cam_obj

        def render_view(fname: str, loc, target, ortho_scale: float):
            cam_data.type = "ORTHO"
            cam_data.ortho_scale = ortho_scale
            cam_obj.location = Vector(loc)
            direction = Vector(target) - cam_obj.location
            cam_obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
            scene.render.filepath = os.path.join(render_dir, fname)
            bpy.ops.render.render(write_still=True)

        # Build visual bone sticks mesh (only for preview renders, not saved into .blend/.glb!)
        bm_b = bmesh.new()
        mat_bone = bpy.data.materials.new("PreviewBone")
        mat_bone.use_nodes = True
        bsdf_b = mat_bone.node_tree.nodes.get("Principled BSDF")
        if bsdf_b:
            bsdf_b.inputs["Base Color"].default_value = (0.15, 0.85, 0.95, 1.0)
        for bd in spec["bones"]:
            p0, p1 = Vector(bd["head"]), Vector(bd["tail"])
            r = 0.004 if bd["group"] in ("Face", "Fingers") else 0.011
            add_capsule_bm(bm_b, p0, p1, r, r * 0.45, segs=6, rings=1)
        me_b = bpy.data.meshes.new("PreviewBones")
        bm_b.to_mesh(me_b)
        bm_b.free()
        me_b.materials.append(mat_bone)
        obj_b = bpy.data.objects.new("PreviewBones", me_b)
        scene.collection.objects.link(obj_b)

        # Hide mannequin partially (set wireframe or hide for pure skeleton check, then show both)
        render_view("df3_humanoid_front_mesh.png", (0.0, -3.0, 0.92), (0.0, 0.0, 0.92), 2.15)
        for o in mesh_col.objects:
            o.hide_render = True
        render_view("df3_humanoid_front_skel.png", (0.0, -3.0, 0.92), (0.0, 0.0, 0.92), 2.15)
        render_view("df3_humanoid_side_skel.png", (3.0, 0.0, 0.92), (0.0, 0.0, 0.92), 2.15)
        render_view("df3_humanoid_face_skel.png", (0.0, -1.2, 1.675), (0.0, -0.06, 1.675), 0.30)
        render_view("df3_humanoid_hand_skel.png", (0.72, -1.0, 1.06), (0.72, 0.0, 1.06), 0.32)

    print(f"BLENDER_OK bones={len(spec['bones'])} bolts={len(spec['bolts'])}")


# ---------------------------------------------------------------------------
# Host CLI entrypoint

def main():
    if "--blender-inner" in sys.argv:
        idx = sys.argv.index("--blender-inner")
        spec_p = sys.argv[idx + 1]
        blend_p = sys.argv[idx + 2]
        glb_p = sys.argv[idx + 3]
        ren_p = sys.argv[idx + 4] if len(sys.argv) > idx + 4 and sys.argv[idx + 4] != "NONE" else None
        run_inside_blender(spec_p, blend_p, glb_p, ren_p)
        return

    ap = argparse.ArgumentParser(description="Build DF3 canonical 99-bone humanoid rig (MDL-15)")
    ap.add_argument("--out-dir", default="/home/ivan/df3/repo/data/shared/model/players/df3_humanoid")
    ap.add_argument("--blender", default=DEFAULT_BLENDER)
    ap.add_argument("--convert", default=DEFAULT_CONVERT)
    ap.add_argument("--stage-dir", default=DEFAULT_STAGE_ROOT)
    ap.add_argument("--render-dir", default=None, help="Optional dir for PNG verification renders")
    args = ap.parse_args()

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    stage_dir = Path(args.stage_dir)
    stage_dir.mkdir(parents=True, exist_ok=True)

    spec = build_canonical_spec()
    ragdoll = build_ragdoll_spec()

    spec_out = out_dir / "skeleton_spec.json"
    ragdoll_out = out_dir / "ragdoll.json"
    spec_out.write_text(json.dumps(spec, indent=2) + "\n", encoding="utf-8")
    ragdoll_out.write_text(json.dumps(ragdoll, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {spec_out} ({spec['bone_count']} bones, {spec['bolt_count']} bolts)")
    print(f"Wrote {ragdoll_out} ({ragdoll['body_count']} ragdoll bodies, {ragdoll['total_mass_kg']} kg)")

    # Stage script + spec on Windows-visible path for Blender 5.2
    stage_script = stage_dir / "build_df3_humanoid.py"
    stage_spec = stage_dir / "skeleton_spec.json"
    stage_blend = stage_dir / "df3_humanoid.blend"
    stage_glb = stage_dir / "df3_humanoid.glb"
    stage_render = stage_dir / "renders"
    shutil.copy2(Path(__file__), stage_script)
    shutil.copy2(spec_out, stage_spec)
    if args.render_dir:
        stage_render.mkdir(parents=True, exist_ok=True)

    cmd = [
        args.blender,
        "--background",
        "--factory-startup",
        "--python", wsl_to_win(stage_script),
        "--",
        "--blender-inner",
        wsl_to_win(stage_spec),
        wsl_to_win(stage_blend),
        wsl_to_win(stage_glb),
        wsl_to_win(stage_render) if args.render_dir else "NONE",
    ]
    print("Running headless Blender 5.2...")
    res = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True)
    if res.returncode != 0 or "BLENDER_OK" not in res.stdout:
        print(res.stdout[-2000:])
        print(res.stderr[-2000:], file=sys.stderr)
        sys.exit(f"Blender failed (rc={res.returncode})")
    print([l for l in res.stdout.splitlines() if "BLENDER_OK" in l][-1])

    # Copy outputs to data/shared/model/players/df3_humanoid/
    blend_dst = out_dir / "df3_humanoid.blend"
    glb_dst = out_dir / "df3_humanoid.glb"
    dfo_dst = out_dir / "model.dfo"
    shutil.copy2(stage_blend, blend_dst)
    shutil.copy2(stage_glb, glb_dst)

    if args.render_dir:
        r_dst = Path(args.render_dir)
        r_dst.mkdir(parents=True, exist_ok=True)
        for png in stage_render.glob("*.png"):
            shutil.copy2(png, r_dst / png.name)

    # Compile .glb -> .dfo 2.0 via df3convert model
    conv_cmd = [args.convert, "model", "--in", str(glb_dst), "--out", str(dfo_dst), "--no-auto-lods"]
    print("Compiling model.dfo via df3convert...")
    cres = subprocess.run(conv_cmd, capture_output=True, text=True)
    if cres.returncode != 0:
        print(cres.stdout)
        print(cres.stderr, file=sys.stderr)
        sys.exit(f"df3convert failed (rc={cres.returncode})")
    print(cres.stdout.strip())

    # Inspect compiled .dfo
    ires = subprocess.run([args.convert, "dfo-inspect", str(dfo_dst)], capture_output=True, text=True)
    print(ires.stdout.strip())


if __name__ == "__main__":
    main()
