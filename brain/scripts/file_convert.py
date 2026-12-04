#!/usr/bin/env python3
"""Universal offline file converter for formats beyond native C++ stb_image/dr_wav/miniz."""
import csv
import json
import os
import shutil
import subprocess
import sys

IMAGE_EXTS = {".png", ".jpg", ".jpeg", ".bmp", ".tga", ".webp", ".tiff", ".tif", ".gif", ".ico", ".avif", ".pdf", ".svg"}
AUDIO_VIDEO_EXTS = {".wav", ".mp3", ".ogg", ".opus", ".flac", ".m4a", ".aac", ".mp4", ".webm", ".mkv", ".mov"}
DOC_EXTS = {".md", ".html", ".htm", ".txt", ".docx", ".rtf", ".odt", ".epub", ".pdf"}
DATA_EXTS = {".json", ".yaml", ".yml", ".csv", ".tsv"}
MESH_EXTS = {".vrm", ".glb", ".gltf", ".obj", ".fbx", ".stl", ".ply", ".dae"}


def resolve_dst(src: str, dst_or_ext: str) -> str:
    dst = dst_or_ext.strip()
    if dst.startswith(".") or ("/" not in dst and "\\" not in dst and "." not in dst):
        ext = dst if dst.startswith(".") else "." + dst.lower()
        stem, _ = os.path.splitext(src)
        return stem + ext
    return dst


def convert_image(src: str, dst: str, src_ext: str, dst_ext: str) -> str:
    if src_ext == ".svg":
        if shutil.which("rsvg-convert") and dst_ext == ".png":
            subprocess.check_call(["rsvg-convert", "-o", dst, src])
            return f"SVG->PNG via rsvg-convert: {dst}"
        if shutil.which("convert"):
            subprocess.check_call(["convert", src, dst])
            return f"Converted via ImageMagick: {dst}"
    try:
        from PIL import Image
        with Image.open(src) as im:
            if dst_ext in (".jpg", ".jpeg") and im.mode in ("RGBA", "LA", "P"):
                im = im.convert("RGB")
            im.save(dst)
        return f"Converted image via Pillow: {src} -> {dst}"
    except Exception:
        if shutil.which("convert"):
            subprocess.check_call(["convert", src, dst])
            return f"Converted image via ImageMagick: {src} -> {dst}"
        raise


def convert_data(src: str, dst: str, src_ext: str, dst_ext: str) -> str:
    data = None
    if src_ext == ".json":
        with open(src, "r", encoding="utf-8") as f:
            data = json.load(f)
    elif src_ext in (".yaml", ".yml"):
        import yaml
        with open(src, "r", encoding="utf-8") as f:
            data = yaml.safe_load(f)
    elif src_ext in (".csv", ".tsv"):
        delim = "\t" if src_ext == ".tsv" else ","
        with open(src, "r", encoding="utf-8", newline="") as f:
            data = list(csv.DictReader(f, delimiter=delim))

    if data is None:
        raise ValueError(f"Unsupported structured source {src_ext}")

    if dst_ext == ".json":
        with open(dst, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=2)
    elif dst_ext in (".yaml", ".yml"):
        import yaml
        with open(dst, "w", encoding="utf-8") as f:
            yaml.safe_dump(data, f, sort_keys=False)
    elif dst_ext in (".csv", ".tsv") and isinstance(data, list) and data and isinstance(data[0], dict):
        delim = "\t" if dst_ext == ".tsv" else ","
        keys = list(data[0].keys())
        with open(dst, "w", encoding="utf-8", newline="") as f:
            w = csv.DictWriter(f, fieldnames=keys, delimiter=delim)
            w.writeheader()
            w.writerows(data)
    else:
        raise ValueError(f"Cannot write structured target {dst_ext}")
    return f"Converted structured data: {src} -> {dst}"


def main():
    if len(sys.argv) < 3:
        print("Usage: file_convert.py <src_path> <dst_path_or_ext>")
        sys.exit(2)

    src = os.path.abspath(sys.argv[1])
    if not os.path.exists(src):
        print(f"ERR: Source file not found: {src}")
        sys.exit(1)

    dst = os.path.abspath(resolve_dst(src, sys.argv[2]))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    src_ext = os.path.splitext(src)[1].lower()
    dst_ext = os.path.splitext(dst)[1].lower()

    if src_ext in DATA_EXTS and dst_ext in DATA_EXTS:
        print(convert_data(src, dst, src_ext, dst_ext))
    elif src_ext in IMAGE_EXTS and dst_ext in IMAGE_EXTS:
        print(convert_image(src, dst, src_ext, dst_ext))
    elif src_ext in AUDIO_VIDEO_EXTS or dst_ext in AUDIO_VIDEO_EXTS:
        if not shutil.which("ffmpeg"):
            raise RuntimeError("ffmpeg not installed in Proot")
        subprocess.check_call(["ffmpeg", "-y", "-i", src, dst], stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
        print(f"Converted media via ffmpeg: {src} -> {dst}")
    elif src_ext in DOC_EXTS and dst_ext in DOC_EXTS:
        if not shutil.which("pandoc"):
            raise RuntimeError("pandoc not installed in Proot")
        subprocess.check_call(["pandoc", src, "-o", dst])
        print(f"Converted document via pandoc: {src} -> {dst}")
    elif src_ext in MESH_EXTS and dst_ext in MESH_EXTS and shutil.which("blender"):
        py_expr = (
            "import bpy, os, sys; "
            "bpy.ops.wm.read_factory_settings(use_empty=True); "
            f"src={src!r}; dst={dst!r}; ext=os.path.splitext(src)[1].lower(); "
            "dext=os.path.splitext(dst)[1].lower(); "
            "(bpy.ops.import_scene.gltf(filepath=src) if ext in ('.glb','.gltf','.vrm') else "
            "bpy.ops.wm.obj_import(filepath=src) if ext=='.obj' else "
            "bpy.ops.import_scene.fbx(filepath=src) if ext=='.fbx' else "
            "bpy.ops.wm.stl_import(filepath=src)); "
            "(bpy.ops.export_scene.gltf(filepath=dst) if dext in ('.glb','.gltf') else "
            "bpy.ops.wm.obj_export(filepath=dst) if dext=='.obj' else "
            "bpy.ops.export_scene.fbx(filepath=dst))"
        )
        subprocess.check_call(["blender", "--background", "--factory-startup", "--python-expr", py_expr])
        print(f"Converted 3D mesh via Blender: {src} -> {dst}")
    else:
        print(f"ERR: Unsupported conversion pair {src_ext} -> {dst_ext}")
        sys.exit(1)

    os.chmod(dst, 0o644)


if __name__ == "__main__":
    main()
