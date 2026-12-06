#!/usr/bin/env python3
"""Builds /opt/lilith/rag/godot_blender_rag.jsonl from curated CLI docs + live Godot --doctool XML + Blender bpy reflection."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

CURATED_CHUNKS = [
    {
        "id": "godot_cli_flags",
        "tool": "godot",
        "topic": "Godot 4 Headless CLI Flags",
        "text": "Run Godot 4 headless in Proot: /opt/lilith/bin/godot --headless --path <proj_dir> [--check-only] [--quit] [--script res://tool.gd] [--export-release <Preset> <out.apk>] [--export-pack <Preset> <out.pck>] [--doctool <xml_dir>].",
    },
    {
        "id": "godot_avatar_skeleton3d",
        "tool": "godot",
        "topic": "Godot 4 Skeleton3D & GLTFDocument Runtime",
        "text": "Godot 4 loads GLB/VRM dynamically via GLTFDocument.new().append_from_file(path, state) + generate_scene(state). Drive humanoid bones via Skeleton3D.find_bone('Head') and set_bone_pose_rotation(idx, Quaternion.from_euler(rot)). Blend animations via AnimationPlayer and AnimationTree.",
    },
    {
        "id": "godot_characterbody3d",
        "tool": "godot",
        "topic": "Godot 4 CharacterBody3D & Physics",
        "text": "In GDScript 4, CharacterBody3D uses velocity: Vector3 and move_and_slide() inside _physics_process(delta); check is_on_floor(), get_slide_collision_count(), and Input.get_vector('move_left','move_right','move_up','move_down').",
    },
    {
        "id": "blender_cli_flags",
        "tool": "blender",
        "topic": "Blender 4 Headless CLI Flags",
        "text": "Run Blender headless without GUI: blender --background --factory-startup --python <script.py> -- <arg1> <arg2>, or inline via blender -b --python-expr 'import bpy; ...'. Arguments after '--' arrive in sys.argv.",
    },
    {
        "id": "blender_gltf_autorig",
        "tool": "blender",
        "topic": "Blender bpy Avatar Import, ARMATURE_AUTO & GLB Export",
        "text": "Use bpy.ops.wm.read_factory_settings(use_empty=True), bpy.ops.import_scene.gltf(filepath=p), construct Armature edit_bones in EDIT mode, return to OBJECT mode, select meshes + active armature, call bpy.ops.object.parent_set(type='ARMATURE_AUTO'), and export with bpy.ops.export_scene.gltf(filepath=out, export_format='GLB', export_skins=True).",
    },
    {
        "id": "offline_apk_compiler",
        "tool": "apk_builder",
        "topic": "Offline On-Device APK Compilation (Gradle --offline & AAPT2+d8)",
        "text": "Compile Android apps offline in Proot via /opt/lilith/scripts/offline_apk_builder.sh <project_dir> [auto|gradle-offline|aapt2-direct]. Uses cached Gradle dependencies when available, or direct aapt2 compile/link -> kotlinc/javac --release 11 -> d8 --min-api 26 -> zipalign -P 16 4 -> apksigner with local keystore into Download/LilithOS/apks.",
    },
    {
        "id": "universal_file_converter",
        "tool": "file_convert",
        "topic": "Universal Offline File Converter (Native C++ + Proot)",
        "text": "Native C++ ctx.maths.convert(src, dst) handles JPG/PNG/BMP/TGA/GIF, WAV<->PCM, and CSV<->JSON in <20ms. Proot /opt/lilith/scripts/file_convert.py extends conversion offline to WebP/AVIF/SVG/TIFF/ICO (Pillow/ImageMagick/rsvg-convert), MP3/OGG/FLAC/MP4 (ffmpeg), DOCX/MD/HTML/PDF (pandoc), YAML, and OBJ/FBX/STL/VRM/GLB (Blender).",
    },
]

GODOT_KEY_CLASSES = {
    "Node3D", "CharacterBody3D", "RigidBody3D", "Skeleton3D",
    "AnimationPlayer", "AnimationTree", "MeshInstance3D", "GLTFDocument",
    "Camera3D", "Area3D", "ResourceLoader",
}


def extract_godot_doctool(godot_bin: str) -> list:
    if not os.path.exists(godot_bin):
        return []
    out = []
    with tempfile.TemporaryDirectory(prefix="lilith_gdoc_") as tmp:
        subprocess.run([godot_bin, "--headless", "--doctool", tmp, "--no-docbase", "--quit"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=45)
        for root_dir, _, files in os.walk(tmp):
            for fn in sorted(files):
                if not fn.endswith(".xml"):
                    continue
                cls = fn[:-4]
                if cls not in GODOT_KEY_CLASSES:
                    continue
                try:
                    tree = ET.parse(os.path.join(root_dir, fn))
                    root = tree.getroot()
                    brief = (root.findtext("brief_description") or "").strip().replace("\n", " ")
                    methods = [m.attrib.get("name", "") for m in root.findall("./methods/method")[:14]]
                    signals = [s.attrib.get("name", "") for s in root.findall("./signals/signal")[:8]]
                    summary = f"Godot 4 Class {cls}: {brief} Methods: {', '.join(methods)}."
                    if signals:
                        summary += f" Signals: {', '.join(signals)}."
                    out.append({"id": f"godot_doc_{cls.lower()}", "tool": "godot", "topic": f"Godot API {cls}", "text": summary[:700]})
                except Exception:
                    continue
    return out


def extract_blender_bpy(blender_bin: str) -> list:
    if not blender_bin:
        return []
    expr = (
        "import bpy, json; "
        "items = ["
        "('import_gltf', str(bpy.ops.import_scene.gltf.__doc__)), "
        "('export_gltf', str(bpy.ops.export_scene.gltf.__doc__)), "
        "('parent_set', str(bpy.ops.object.parent_set.__doc__)), "
        "('armature', str(bpy.types.Armature.__doc__))"
        "]; "
        "print(json.dumps(items))"
    )
    try:
        res = subprocess.run([blender_bin, "--background", "--factory-startup", "--python-expr", expr],
                             capture_output=True, text=True, timeout=30)
        for line in res.stdout.splitlines():
            if line.startswith("[["):
                pairs = json.loads(line)
                return [
                    {"id": f"blender_bpy_{k}", "tool": "blender", "topic": f"Blender bpy.{k}", "text": v.replace("\n", " ")[:680]}
                    for k, v in pairs
                ]
    except Exception:
        pass
    return []


def extract_el4cteo_blender_skills(skills_root: str = "/opt/lilith/skills/blender-skills/skills") -> list:
    """Indexes compact 1-line trigger summaries for all 28 EL4CTEO/blender-skills modules (Stage 1 lazy RAG)."""
    out = []
    if os.path.isdir(skills_root):
        for slug in sorted(os.listdir(skills_root)):
            sdir = os.path.join(skills_root, slug)
            smd = os.path.join(sdir, "SKILL.md")
            if not os.path.isfile(smd):
                continue
            desc = ""
            with open(smd, "r", encoding="utf-8", errors="ignore") as f:
                for idx, line in enumerate(f):
                    if idx > 28:
                        break
                    s = line.strip()
                    if s.startswith("description:"):
                        desc = s.split(":", 1)[1].strip().strip("\"'")
                        break
                    if not desc and s and not s.startswith("#") and not s.startswith("---"):
                        desc = s
            py_scripts = []
            scr_dir = os.path.join(sdir, "scripts")
            if os.path.isdir(scr_dir):
                py_scripts = sorted(fn for fn in os.listdir(scr_dir) if fn.endswith(".py"))
            text = (
                f"Skill /{slug}: {desc[:260]} "
                f"(SKILL.md={smd}"
                + (f"; scripts={','.join(py_scripts[:4])}" if py_scripts else "")
                + "; run headless via blender --background --python, skip MCP daemon on Android)"
            )
            out.append({
                "id": f"bskill_{slug}",
                "tool": "blender_skill",
                "skill": slug,
                "topic": f"Blender Skill {slug}",
                "text": text[:680],
            })
        if out:
            return out

    fallback = {
        "blender-core": "Foundation Blender rules, script boundaries & headless execution.",
        "blender-director": "Multi-step orchestrator decomposing complex 3D prompts across specialist skills.",
        "blender-retopology-uv": "Quadriflow/Decimate/Planar retopo, seams, UDIMs & lightmap UV2 packing.",
        "blender-asset-qa": "Automated qa_check.py geometry gate for non-manifold edges, inverted normals & scale.",
        "blender-asset-optimization": "LOD chains, mesh decimation, cleanup & polygon budget optimization.",
        "blender-hardsurface-modeling": "Bevels, booleans, weighted normals & hard-surface modifier stacks.",
        "blender-sculpting": "Dynamic topology, voxel remesh & organic sculpting cleanup.",
        "blender-pbr-materials": "Principled BSDF procedural node graphs & PBR texture slot setup.",
        "blender-baking": "Normal, ambient occlusion, roughness & combined texture map baking (low-sample CPU-safe).",
        "blender-rigging": "Armatures, bone constraints, control rigs & automatic heat weights.",
        "blender-animation": "Keyframes, F-curves & NLA actions (note 4.x fcurves vs 5.2 channelbag API).",
        "blender-geometry-nodes": "Procedural Geometry Nodes trees & parametric scattering.",
        "blender-export-pipelines": "Engine-ready GLB/GLTF/FBX/USD exports for Godot, Unity & Unreal.",
        "blender-pipeline-automation": "Headless batch_process.py directory scanning & batch conversion.",
    }
    for slug, desc in fallback.items():
        out.append({
            "id": f"bskill_{slug}",
            "tool": "blender_skill",
            "skill": slug,
            "topic": f"Blender Skill {slug}",
            "text": f"Skill /{slug}: {desc} (Clones to /opt/lilith/skills/blender-skills/skills/{slug} on Setup Wizard).",
        })
    return out


def main(out_path: str = "/opt/lilith/rag/godot_blender_rag.jsonl") -> None:
    chunks = list(CURATED_CHUNKS)
    chunks.extend(extract_el4cteo_blender_skills())
    chunks.extend(extract_godot_doctool("/opt/lilith/bin/godot"))
    blender_bin = shutil.which("blender") or ""
    chunks.extend(extract_blender_bpy(blender_bin))

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        for row in chunks:
            f.write(json.dumps(row, ensure_ascii=False) + "\n")
    print(f"Wrote {len(chunks)} Godot/Blender RAG chunks to {out_path}")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "/opt/lilith/rag/godot_blender_rag.jsonl")
