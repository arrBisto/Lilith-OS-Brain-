#!/usr/bin/env python3
import struct
import sys

def fnv1a_64(s: str) -> int:
    h = 14695981039346656037
    for b in s.encode("utf-8"):
        h ^= b
        h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h

DEFAULT_ENTRIES = {
    "calculus_deriv": "d/dx(x^n)=n*x^(n-1); product:(fg)'=f'g+fg'; chain:d/dx f(g(x))=f'(g(x))g'(x)",
    "game_verlet": "x_{n+1} = 2*x_n - x_{n-1} + a*dt^2; velocity ~ (x_{n+1} - x_{n-1}) / (2*dt)",
    "game_spring": "F = -k*(x - x_rest) - c*v; omega_n = sqrt(k/m), damping ratio zeta = c / (2*sqrt(k*m))",
    "game_pbr": "Cook-Torrance: f_spec = (D * F * G) / (4 * max(NdotL * NdotV, 1e-4)); F_schlick = F0 + (1-F0)*(1-HdotV)^5",
    "re_arm64_abi": "AAPCS64: args X0-X7 (V0-V7 FP), return X0, link reg X30 (LR), frame X29 (FP), 16B stack align",
    "re_page_align": "align_up(x, p) = (x + p - 1) & ~(p - 1); Android ELF pages: 4KB (0x1000) & 16KB (0x4000)",
    "re_crypto_magic": "0x9E3779B9=TEA/GoldenRatio | 0xEDB88320=CRC32 | 0x67452301=MD5/SHA1 | 0x6A09E667=SHA256",
    "app_dp_px": "px = dp * (dpi / 160); mdpi=1x, hdpi=1.5x, xhdpi=2x, xxhdpi=3x, xxxhdpi=4x",
    "app_frame_budget": "60Hz=16.67ms | 90Hz=11.11ms | 120Hz=8.33ms per frame (UI+draw+GPU)",
    "app_gguf_ram": "Weights_MB ~ params_B * 1000 * bpw / 8; Q8_0 KV_MB ~ 2 * layers * kv_heads * head_dim * ctx * 1.06 / 1e6",
    "blender_cli": "blender --background --factory-startup --python script.py -- <arg1> <arg2>; bpy.ops.import_scene.gltf / export_scene.gltf",
    "blender_rig": "edit_bones Hips->Spine->Chest->Neck->Head + L/R UpperArm/LowerArm/Hand/UpperLeg/LowerLeg/Foot; parent_set(type='ARMATURE_AUTO')",
    "godot_cli": "godot --headless --path <dir> [--check-only] [--script res://s.gd] [--doctool xml_dir] [--export-pack Preset out.pck]",
    "godot_avatar": "GLTFDocument.append_from_file() -> Skeleton3D.set_bone_pose_rotation(idx, quat) + AnimationTree + CharacterBody3D.move_and_slide()",
}

def main(out_path: str = "grimoire.bin") -> None:
    hashed = sorted((fnv1a_64(k), v.encode("utf-8")) for k, v in DEFAULT_ENTRIES.items())
    header_size = 16  # magic(4) + version(4) + count(8)
    table_size = len(hashed) * 16  # keyHash(8) + offset(4) + length(4)
    offset = header_size + table_size
    entries_bin = bytearray()
    payload_bin = bytearray()
    for h, val in hashed:
        entries_bin += struct.pack("<QII", h, offset, len(val))
        payload_bin += val
        offset += len(val)
    with open(out_path, "wb") as f:
        f.write(struct.pack("<IIQ", 0x4C494C54, 1, len(hashed)))
        f.write(entries_bin)
        f.write(payload_bin)
    print(f"Wrote {len(hashed)} zero-copy entries to {out_path} ({offset} bytes)")

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "grimoire.bin")
