#!/usr/bin/env python3
"""Headless Blender CLI Avatar Inspector, Bone Retargeter & Humanoid Auto-Rigger.
Run inside Proot Kali:
  blender --background --factory-startup --python /opt/lilith/scripts/blender_avatar_rig.py -- <input_model> <out_glb>
"""
import json
import os
import sys
import tempfile
import zipfile

import bpy
from mathutils import Vector

BONE_REMAP = {
    "pelvis": "Hips",
    "hips": "Hips",
    "mixamorig:hips": "Hips",
    "bip01_pelvis": "Hips",
    "spine": "Spine",
    "spine_01": "Spine",
    "mixamorig:spine": "Spine",
    "spine_02": "Chest",
    "chest": "Chest",
    "upperchest": "UpperChest",
    "mixamorig:spine2": "UpperChest",
    "neck": "Neck",
    "mixamorig:neck": "Neck",
    "head": "Head",
    "mixamorig:head": "Head",
    "upperarm_l": "LeftUpperArm",
    "leftupperarm": "LeftUpperArm",
    "mixamorig:leftarm": "LeftUpperArm",
    "lowerarm_l": "LeftLowerArm",
    "leftlowerarm": "LeftLowerArm",
    "mixamorig:leftforearm": "LeftLowerArm",
    "hand_l": "LeftHand",
    "lefthand": "LeftHand",
    "mixamorig:lefthand": "LeftHand",
    "upperarm_r": "RightUpperArm",
    "rightupperarm": "RightUpperArm",
    "mixamorig:rightarm": "RightUpperArm",
    "lowerarm_r": "RightLowerArm",
    "rightlowerarm": "RightLowerArm",
    "mixamorig:rightforearm": "RightLowerArm",
    "hand_r": "RightHand",
    "righthand": "RightHand",
    "mixamorig:righthand": "RightHand",
    "thigh_l": "LeftUpperLeg",
    "leftupperleg": "LeftUpperLeg",
    "mixamorig:leftupleg": "LeftUpperLeg",
    "calf_l": "LeftLowerLeg",
    "leftlowerleg": "LeftLowerLeg",
    "mixamorig:leftleg": "LeftLowerLeg",
    "foot_l": "LeftFoot",
    "leftfoot": "LeftFoot",
    "mixamorig:leftfoot": "LeftFoot",
    "thigh_r": "RightUpperLeg",
    "rightupperleg": "RightUpperLeg",
    "mixamorig:rightupleg": "RightUpperLeg",
    "calf_r": "RightLowerLeg",
    "rightlowerleg": "RightLowerLeg",
    "mixamorig:rightleg": "RightLowerLeg",
    "foot_r": "RightFoot",
    "rightfoot": "RightFoot",
    "mixamorig:rightfoot": "RightFoot",
}


def safe_extract_zip(zip_path: str, tmp_dir: str) -> str:
    exts = (".vrm", ".glb", ".gltf", ".fbx", ".obj")
    found = ""
    real_root = os.path.realpath(tmp_dir)
    with zipfile.ZipFile(zip_path, "r") as zf:
        for member in zf.infolist():
            if member.is_dir():
                continue
            dest = os.path.realpath(os.path.join(tmp_dir, member.filename))
            if not dest.startswith(real_root + os.sep):
                raise ValueError(f"Blocked unsafe zip path: {member.filename}")
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with zf.open(member, "r") as src, open(dest, "wb") as dst:
                dst.write(src.read())
            if not found and dest.lower().endswith(exts):
                found = dest
    return found


def import_model(path: str) -> None:
    low = path.lower()
    if low.endswith((".glb", ".gltf", ".vrm")):
        bpy.ops.import_scene.gltf(filepath=path)
    elif low.endswith(".fbx"):
        bpy.ops.import_scene.fbx(filepath=path)
    elif low.endswith(".obj"):
        bpy.ops.wm.obj_import(filepath=path)
    else:
        raise ValueError(f"Unsupported 3D format: {path}")


def normalize_existing_armature(arm_obj) -> int:
    renamed = 0
    for bone in arm_obj.data.bones:
        norm = BONE_REMAP.get(bone.name.strip().lower())
        if norm and bone.name != norm:
            bone.name = norm
            renamed += 1
    return renamed


def build_humanoid_armature(meshes) -> object:
    min_pt = Vector((1e9, 1e9, 1e9))
    max_pt = Vector((-1e9, -1e9, -1e9))
    for obj in meshes:
        for corner in obj.bound_box:
            w = obj.matrix_world @ Vector(corner)
            min_pt.x = min(min_pt.x, w.x)
            min_pt.y = min(min_pt.y, w.y)
            min_pt.z = min(min_pt.z, w.z)
            max_pt.x = max(max_pt.x, w.x)
            max_pt.y = max(max_pt.y, w.y)
            max_pt.z = max(max_pt.z, w.z)

    h = max(0.5, max_pt.z - min_pt.z)
    cx = 0.5 * (min_pt.x + max_pt.x)
    cy = 0.5 * (min_pt.y + max_pt.y)
    base_z = min_pt.z

    def pt(dx_frac: float, dy_frac: float, dz_frac: float) -> Vector:
        return Vector((cx + dx_frac * h, cy + dy_frac * h, base_z + dz_frac * h))

    arm_data = bpy.data.armatures.new("LilithHumanoidRig")
    arm_obj = bpy.data.objects.new("Armature", arm_data)
    bpy.context.collection.objects.link(arm_obj)
    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.object.mode_set(mode="EDIT")

    eb = arm_data.edit_bones
    specs = [
        ("Hips", None, pt(0.0, 0.0, 0.52), pt(0.0, 0.0, 0.60)),
        ("Spine", "Hips", pt(0.0, 0.0, 0.60), pt(0.0, 0.0, 0.72)),
        ("Chest", "Spine", pt(0.0, 0.0, 0.72), pt(0.0, 0.0, 0.82)),
        ("Neck", "Chest", pt(0.0, 0.0, 0.82), pt(0.0, 0.0, 0.88)),
        ("Head", "Neck", pt(0.0, 0.0, 0.88), pt(0.0, 0.0, 0.99)),
        ("LeftShoulder", "Chest", pt(0.03, 0.0, 0.80), pt(0.10, 0.0, 0.81)),
        ("LeftUpperArm", "LeftShoulder", pt(0.10, 0.0, 0.81), pt(0.24, 0.0, 0.79)),
        ("LeftLowerArm", "LeftUpperArm", pt(0.24, 0.0, 0.79), pt(0.38, 0.0, 0.77)),
        ("LeftHand", "LeftLowerArm", pt(0.38, 0.0, 0.77), pt(0.45, 0.0, 0.76)),
        ("RightShoulder", "Chest", pt(-0.03, 0.0, 0.80), pt(-0.10, 0.0, 0.81)),
        ("RightUpperArm", "RightShoulder", pt(-0.10, 0.0, 0.81), pt(-0.24, 0.0, 0.79)),
        ("RightLowerArm", "RightUpperArm", pt(-0.24, 0.0, 0.79), pt(-0.38, 0.0, 0.77)),
        ("RightHand", "RightLowerArm", pt(-0.38, 0.0, 0.77), pt(-0.45, 0.0, 0.76)),
        ("LeftUpperLeg", "Hips", pt(0.06, 0.0, 0.51), pt(0.06, 0.0, 0.28)),
        ("LeftLowerLeg", "LeftUpperLeg", pt(0.06, 0.0, 0.28), pt(0.06, 0.0, 0.06)),
        ("LeftFoot", "LeftLowerLeg", pt(0.06, 0.0, 0.06), pt(0.06, -0.09, 0.01)),
        ("RightUpperLeg", "Hips", pt(-0.06, 0.0, 0.51), pt(-0.06, 0.0, 0.28)),
        ("RightLowerLeg", "RightUpperLeg", pt(-0.06, 0.0, 0.28), pt(-0.06, 0.0, 0.06)),
        ("RightFoot", "RightLowerLeg", pt(-0.06, 0.0, 0.06), pt(-0.06, -0.09, 0.01)),
    ]
    created = {}
    for name, parent_name, head, tail in specs:
        b = eb.new(name)
        b.head = head
        b.tail = tail
        if parent_name:
            b.parent = created[parent_name]
        created[name] = b

    bpy.ops.object.mode_set(mode="OBJECT")
    bpy.ops.object.select_all(action="DESELECT")
    for m in meshes:
        m.select_set(True)
    arm_obj.select_set(True)
    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.object.parent_set(type="ARMATURE_AUTO")
    return arm_obj


def main() -> None:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    if len(argv) < 2:
        print(json.dumps({"status": "error", "error": "Usage: blender_avatar_rig.py -- <input> <out_glb>"}))
        sys.exit(2)

    input_path, out_glb = argv[0], argv[1]
    bpy.ops.wm.read_factory_settings(use_empty=True)

    with tempfile.TemporaryDirectory(prefix="lilith_rig_") as tmp_dir:
        resolved = safe_extract_zip(input_path, tmp_dir) if input_path.lower().endswith(".zip") else input_path
        if not resolved or not os.path.exists(resolved):
            print(json.dumps({"status": "error", "error": f"No 3D avatar file found inside {input_path}"}))
            sys.exit(1)

        import_model(resolved)
        meshes = [o for o in bpy.data.objects if o.type == "MESH"]
        armatures = [o for o in bpy.data.objects if o.type == "ARMATURE"]

        if armatures:
            renamed = sum(normalize_existing_armature(a) for a in armatures)
            bone_count = sum(len(a.data.bones) for a in armatures)
            mode = "retargeted"
        else:
            if not meshes:
                print(json.dumps({"status": "error", "error": "Imported scene has no meshes"}))
                sys.exit(1)
            arm_obj = build_humanoid_armature(meshes)
            renamed = len(arm_obj.data.bones)
            bone_count = renamed
            mode = "autorigged"

        os.makedirs(os.path.dirname(os.path.abspath(out_glb)), exist_ok=True)
        bpy.ops.export_scene.gltf(filepath=out_glb, export_format="GLB", export_skins=True)
        print(json.dumps({
            "status": "ok",
            "mode": mode,
            "input": resolved,
            "output": out_glb,
            "meshes": len(meshes),
            "bones": bone_count,
            "normalizedBones": renamed,
        }))


if __name__ == "__main__":
    main()
