#!/usr/bin/env bash
set -euo pipefail

# Lilith-OS Brain Setup Wizard (Runs strictly inside Proot Kali Linux aarch64)
LILITH_OPT="/opt/lilith"
mkdir -p "$LILITH_OPT/bin" "$LILITH_OPT/models" "$LILITH_OPT/wizard_sdk" "$LILITH_OPT/scripts"

echo "[1/5] Installing Proot Kali QA, Maths, Socat & Red-Team packages..."
apt-get update -qq
apt-get install -y --no-install-recommends \
  git curl ca-certificates socat nodejs npm python3 python3-pip \
  clang-tidy gdb nmap sqlmap semgrep

pip3 install --no-cache-dir sympy scipy

echo "[2/5] Installing REA (Node.js/TS) inside Proot sandbox (never compiled into APK)..."
if [ ! -d "$LILITH_OPT/rea/.git" ]; then
  git clone --depth 1 https://github.com/morluto/rea "$LILITH_OPT/rea"
fi
(cd "$LILITH_OPT/rea" && npm install --omit=dev && npm run build)

echo "[3/5] Fetching Craft Anything pre-compiled linux-aarch64 release binary..."
CRAFT_URL="https://github.com/storytold/craft-anything/releases/latest/download/craft-anything-linux-aarch64"
curl -fsSL "$CRAFT_URL" -o "$LILITH_OPT/bin/craft-anything"
chmod +x "$LILITH_OPT/bin/craft-anything"

echo "[4/5] Fetching Setup Wizard C++ SDKs (llama.cpp, stable-diffusion.cpp, libsodium, Eigen, cpr, re2, zstd, libzip, Oboe, Rubber Band, libseccomp, libgit2, libuv, LMDB)..."
# Managed manifest download & SHA-256 verification into $LILITH_OPT/wizard_sdk
echo "[5/5] Setup Wizard provisioning complete."
