#!/usr/bin/env bash
set -euo pipefail

# Lilith-OS Brain Setup Wizard (Runs strictly inside Proot Kali Linux aarch64)
LILITH_OPT="/opt/lilith"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BRAIN_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
mkdir -p "$LILITH_OPT/bin" "$LILITH_OPT/models" "$LILITH_OPT/wizard_sdk" "$LILITH_OPT/scripts" "$LILITH_OPT/plugins" "$LILITH_OPT/rag" "$LILITH_OPT/grimoire"

echo "[1/6] Installing Proot Kali QA, Maths, Blender Headless, Socat & Red-Team packages..."
apt-get update -qq
apt-get install -y --no-install-recommends \
  git curl ca-certificates unzip socat nodejs npm python3 python3-pip \
  clang-tidy gdb nmap sqlmap semgrep blender

pip3 install --no-cache-dir sympy scipy

echo "[2/6] Installing REA (Node.js/TS) inside Proot sandbox (never compiled into APK)..."
if [ ! -d "$LILITH_OPT/rea/.git" ]; then
  git clone --depth 1 https://github.com/morluto/rea "$LILITH_OPT/rea"
fi
(cd "$LILITH_OPT/rea" && npm install --omit=dev && npm run build)

echo "[3/6] Fetching Craft Anything & Godot 4 linux.arm64 headless binaries..."
CRAFT_URL="https://github.com/storytold/craft-anything/releases/latest/download/craft-anything-linux-aarch64"
curl -fsSL "$CRAFT_URL" -o "$LILITH_OPT/bin/craft-anything"
chmod +x "$LILITH_OPT/bin/craft-anything"

GODOT_VER="${GODOT_VER:-4.3-stable}"
GODOT_ZIP="/tmp/Godot_v${GODOT_VER}_linux.arm64.zip"
GODOT_URL="https://github.com/godotengine/godot/releases/download/${GODOT_VER}/Godot_v${GODOT_VER}_linux.arm64.zip"
if curl -fsSL "$GODOT_URL" -o "$GODOT_ZIP"; then
  unzip -qo "$GODOT_ZIP" -d "$LILITH_OPT/bin/"
  mv -f "$LILITH_OPT/bin/Godot_v${GODOT_VER}_linux.arm64" "$LILITH_OPT/bin/godot"
  chmod +x "$LILITH_OPT/bin/godot"
  rm -f "$GODOT_ZIP"
fi

echo "[4/6] Syncing Brain helper scripts & LuaJIT wrappers into $LILITH_OPT..."
cp -f "$BRAIN_ROOT/scripts/"*.py "$BRAIN_ROOT/scripts/"*.sh "$LILITH_OPT/scripts/" 2>/dev/null || true
cp -f "$BRAIN_ROOT/plugins/"*.lua "$LILITH_OPT/plugins/" 2>/dev/null || true

echo "[5/6] Building mmap Grimoire + local Godot/Blender API RAG corpus..."
python3 "$LILITH_OPT/scripts/build_grimoire.py" "$LILITH_OPT/grimoire/grimoire.bin"
python3 "$LILITH_OPT/scripts/build_tool_rag.py" "$LILITH_OPT/rag/godot_blender_rag.jsonl"

echo "[6/6] Setup Wizard C++ SDK sync & provisioning complete."
