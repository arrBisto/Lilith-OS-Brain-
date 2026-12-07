#!/usr/bin/env bash
set -euo pipefail

# Lilith-OS Brain Setup Wizard (Runs strictly inside Proot Kali Linux aarch64)
LILITH_OPT="/opt/lilith"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BRAIN_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
LILITH_DATA_DIR="${LILITH_DATA_DIR:-$BRAIN_ROOT}"
mkdir -p "$LILITH_OPT/bin" "$LILITH_OPT/models" "$LILITH_OPT/wizard_sdk" "$LILITH_OPT/scripts" "$LILITH_OPT/plugins" "$LILITH_OPT/rag" "$LILITH_OPT/grimoire" "$LILITH_OPT/android_sdk" "$LILITH_OPT/gradle_cache" "$LILITH_OPT/keys" "$LILITH_OPT/skills"
mkdir -p "$LILITH_DATA_DIR/bin" "$LILITH_DATA_DIR/ssl" "$LILITH_DATA_DIR/models" "$LILITH_DATA_DIR/tts" "$LILITH_DATA_DIR/vad" "$LILITH_DATA_DIR/lib" "$LILITH_DATA_DIR/grimoire" "$LILITH_DATA_DIR/rag" "$LILITH_DATA_DIR/skills"
mkdir -p "$BRAIN_ROOT/third_party/compiled/stb" "$BRAIN_ROOT/third_party/wizard/include"
cp -f "$SCRIPT_DIR/setup_wizard_proot.sh" "$LILITH_DATA_DIR/setup_wizard_proot.sh" 2>/dev/null || true

echo "[1/7] Installing Proot Kali QA, Maths, Offline APK Builder, Media Converters & Red-Team packages..."
apt-get update -qq
apt-get install -y --no-install-recommends \
  git curl ca-certificates unzip zip socat nodejs npm python3 python3-pip cmake ninja-build \
  openjdk-17-jdk-headless aapt2 apksigner zipalign gradle dx ffmpeg pandoc imagemagick \
  clang-tidy gdb nmap sqlmap semgrep blender proot libssl-dev libvulkan-dev libgmp-dev libmpfr-dev libmpc-dev || true

if command -v proot >/dev/null 2>&1; then
  cp -f "$(command -v proot)" "$LILITH_OPT/bin/proot" 2>/dev/null || true
  cp -f "$(command -v proot)" "$LILITH_DATA_DIR/bin/proot" 2>/dev/null || true
  chmod +x "$LILITH_DATA_DIR/bin/proot" "$LILITH_OPT/bin/proot" 2>/dev/null || true
fi

apt-get install -y --no-install-recommends android-sdk-platform-23 d8 >/dev/null 2>&1 || true
if [ -d "/usr/lib/android-sdk/platforms" ] && [ -z "$(ls -A "$LILITH_OPT/android_sdk/platforms" 2>/dev/null)" ]; then
  mkdir -p "$LILITH_OPT/android_sdk/platforms" "$LILITH_OPT/android_sdk/build-tools"
  ln -sfn /usr/lib/android-sdk/platforms/* "$LILITH_OPT/android_sdk/platforms/" 2>/dev/null || true
fi

pip3 install --no-cache-dir sympy scipy z3-solver gmpy2 capstone pillow pyyaml

echo "[2/7] Fetching Setup Wizard C++ headers & SDKs (whisper.cpp, sherpa-onnx, sqlite-vec, tree-sitter, stb_image + stb_image_write, cacert)..."
curl -fsSL https://curl.se/ca/cacert.pem -o "$LILITH_OPT/wizard_sdk/cacert.pem" || true
if [ -f "$LILITH_OPT/wizard_sdk/cacert.pem" ]; then
  cp -f "$LILITH_OPT/wizard_sdk/cacert.pem" "$LILITH_DATA_DIR/ssl/cacert.pem" || true
fi
curl -fsSL https://raw.githubusercontent.com/nothings/stb/master/stb_image.h -o "$BRAIN_ROOT/third_party/compiled/stb/stb_image.h" || true
curl -fsSL https://raw.githubusercontent.com/nothings/stb/master/stb_image_write.h -o "$BRAIN_ROOT/third_party/compiled/stb/stb_image_write.h" || true

SHERPA_VER="${SHERPA_VER:-v1.10.39}"
SHERPA_TAR="/tmp/sherpa-onnx-${SHERPA_VER}-linux-aarch64-shared.tar.bz2"
if [ ! -d "$LILITH_OPT/wizard_sdk/sherpa-onnx" ]; then
  curl -fsSL "https://github.com/k2-fsa/sherpa-onnx/releases/download/${SHERPA_VER}/sherpa-onnx-${SHERPA_VER}-linux-aarch64-shared.tar.bz2" -o "$SHERPA_TAR" && {
    mkdir -p "$LILITH_OPT/wizard_sdk/sherpa-onnx"
    tar -xjf "$SHERPA_TAR" -C "$LILITH_OPT/wizard_sdk/sherpa-onnx" --strip-components=1
    rm -f "$SHERPA_TAR"
  } || true
fi

if [ ! -d "$LILITH_OPT/wizard_sdk/whisper.cpp/.git" ]; then
  git clone --depth 1 https://github.com/ggerganov/whisper.cpp "$LILITH_OPT/wizard_sdk/whisper.cpp" || true
fi
if [ ! -d "$LILITH_OPT/wizard_sdk/tree-sitter/.git" ]; then
  git clone --depth 1 https://github.com/tree-sitter/tree-sitter "$LILITH_OPT/wizard_sdk/tree-sitter" || true
fi
if [ ! -d "$LILITH_OPT/wizard_sdk/sqlite-vec/.git" ]; then
  git clone --depth 1 https://github.com/asg017/sqlite-vec "$LILITH_OPT/wizard_sdk/sqlite-vec" || true
fi

echo "[3/7] Installing REA (Node.js/TS) inside Proot sandbox (never compiled into APK)..."
if [ ! -d "$LILITH_OPT/rea/.git" ]; then
  git clone --depth 1 https://github.com/morluto/rea "$LILITH_OPT/rea"
fi
(cd "$LILITH_OPT/rea" && npm install --omit=dev && npm run build)

echo "[4/7] Fetching Craft Anything & Godot 4 linux.arm64 headless binaries..."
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

echo "[5/7] Cloning lazy EL4CTEO/blender-skills (28 headless modules, no MCP daemon) & syncing Harness staging paths..."
if [ ! -d "$LILITH_OPT/skills/blender-skills/.git" ]; then
  git clone --depth 1 https://github.com/EL4CTEO/blender-skills "$LILITH_OPT/skills/blender-skills" || true
fi
ln -sfn "$LILITH_OPT/skills/blender-skills" "$LILITH_DATA_DIR/skills/blender-skills" 2>/dev/null || true
cp -f "$BRAIN_ROOT/scripts/"*.py "$BRAIN_ROOT/scripts/"*.sh "$LILITH_OPT/scripts/" 2>/dev/null || true
cp -f "$BRAIN_ROOT/plugins/"*.lua "$LILITH_OPT/plugins/" 2>/dev/null || true

# Stage audio/speech/sqlite-vec/tree-sitter assets under LILITH_DATA_DIR paths expected by the Android Harness
curl -fsSL "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.en.bin" -o "$LILITH_DATA_DIR/models/ggml-base.en.bin" 2>/dev/null || true
if [ -f "$LILITH_OPT/models/silero_vad.onnx" ] || curl -fsSL "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/silero_vad.onnx" -o "$LILITH_OPT/models/silero_vad.onnx" 2>/dev/null; then
  cp -f "$LILITH_OPT/models/silero_vad.onnx" "$LILITH_DATA_DIR/vad/silero_vad.onnx" 2>/dev/null || true
fi
if [ -d "$LILITH_OPT/models/kokoro-en-v0_19" ]; then
  ln -sfn "$LILITH_OPT/models/kokoro-en-v0_19" "$LILITH_DATA_DIR/tts/kokoro-en-v0_19" 2>/dev/null || true
fi
if [ -f "$LILITH_OPT/wizard_sdk/sqlite-vec/dist/vec0.so" ]; then
  cp -f "$LILITH_OPT/wizard_sdk/sqlite-vec/dist/vec0.so" "$LILITH_DATA_DIR/lib/vec0.so" 2>/dev/null || true
fi
if [ -f "$LILITH_OPT/wizard_sdk/tree-sitter/libtree-sitter.so" ]; then
  cp -f "$LILITH_OPT/wizard_sdk/tree-sitter/libtree-sitter.so" "$LILITH_DATA_DIR/lib/libtree-sitter.so" 2>/dev/null || true
fi

echo "[6/7] Building mmap Grimoire + local Godot/Blender 28-Skill RAG corpus..."
python3 "$LILITH_OPT/scripts/build_grimoire.py" "$LILITH_OPT/grimoire/grimoire.bin"
cp -f "$LILITH_OPT/grimoire/grimoire.bin" "$LILITH_DATA_DIR/grimoire/grimoire.bin" 2>/dev/null || true
python3 "$LILITH_OPT/scripts/build_tool_rag.py" "$LILITH_OPT/rag/godot_blender_rag.jsonl"
cp -f "$LILITH_OPT/rag/godot_blender_rag.jsonl" "$LILITH_DATA_DIR/rag/godot_blender_rag.jsonl" 2>/dev/null || true

echo "[7/7] Setup Wizard C++ SDK sync & Harness LILITH_DATA_DIR staging complete."
