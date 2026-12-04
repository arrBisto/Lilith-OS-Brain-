#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="${1:-/workspace/android_app}"
PIPELINE_MODE="${2:-auto}"
OUT_DIR="/storage/emulated/0/Download/LilithOS/apks"
SDK_ROOT="${ANDROID_SDK_ROOT:-/opt/lilith/android_sdk}"
export GRADLE_USER_HOME="${GRADLE_USER_HOME:-/opt/lilith/gradle_cache}"
KEY_DIR="/opt/lilith/keys"
mkdir -p "$OUT_DIR" "$KEY_DIR"

if [ ! -d "$PROJECT_DIR" ]; then
  echo "ERR: Project directory not found: $PROJECT_DIR"
  exit 1
fi

cd "$PROJECT_DIR"
PROJ_NAME="$(basename "$PROJECT_DIR" | tr -cs 'A-Za-z0-9._-' '_')"
KS_PATH="${LILITH_KEYSTORE:-$KEY_DIR/lilith_local_debug.keystore}"
KS_PASS="${LILITH_KEYSTORE_PASS:-lilith_offline_dev}"
KS_ALIAS="${LILITH_KEYSTORE_ALIAS:-lilithdebug}"

# Auto-create a local device debug keystore offline if none provided (never hardcoded in binary)
if [ ! -f "$KS_PATH" ] && command -v keytool >/dev/null 2>&1; then
  keytool -genkeypair -v -keystore "$KS_PATH" -storepass "$KS_PASS" -keypass "$KS_PASS" \
    -alias "$KS_ALIAS" -keyalg RSA -keysize 2048 -validity 3650 \
    -dname "CN=LilithLocal, OU=OfflineBuild, O=LilithOS, L=Device, C=US" >/dev/null 2>&1 || true
fi

find_tool() {
  local name="$1"
  if command -v "$name" >/dev/null 2>&1; then
    command -v "$name"
    return 0
  fi
  find "$SDK_ROOT/build-tools" -maxdepth 2 -type f -name "$name" 2>/dev/null | sort -V | tail -n 1
}

find_android_jar() {
  find "$SDK_ROOT/platforms" -maxdepth 2 -type f -name "android.jar" 2>/dev/null | sort -V | tail -n 1
}

if [ "$PIPELINE_MODE" != "aapt2-direct" ] && { [ -f "./gradlew" ] || [ -f "./build.gradle" ] || [ -f "./build.gradle.kts" ]; }; then
  echo "[APK Offline Builder] Using Gradle --offline mode in $PROJECT_DIR..."
  export ANDROID_HOME="$SDK_ROOT"
  export ANDROID_SDK_ROOT="$SDK_ROOT"
  GRADLE_OPTS="-Dorg.gradle.daemon=false -Xmx1536m"
  export GRADLE_OPTS

  if [ -f "./gradlew" ]; then
    chmod +x ./gradlew
    ./gradlew assembleDebug --offline --no-daemon
  elif command -v gradle >/dev/null 2>&1; then
    gradle assembleDebug --offline --no-daemon
  else
    echo "WARN: gradlew/gradle binary missing; falling back to direct AAPT2/d8 pipeline..."
  fi

  BUILT_APK="$(find "$PROJECT_DIR" -path "*/outputs/apk/*.apk" -type f 2>/dev/null | head -n 1 || true)"
  if [ -n "$BUILT_APK" ] && [ -f "$BUILT_APK" ]; then
    FINAL_APK="$OUT_DIR/${PROJ_NAME}_offline.apk"
    cp -f "$BUILT_APK" "$FINAL_APK"
    chmod 0644 "$FINAL_APK"
    SHA="$(sha256sum "$FINAL_APK" | awk '{print $1}')"
    echo "APK_OK path=$FINAL_APK pipeline=gradle-offline sha256=$SHA"
    exit 0
  fi
fi

# Direct zero-network AAPT2 -> javac/kotlinc -> d8 -> zipalign -> apksigner pipeline
MANIFEST="$(find "$PROJECT_DIR" -maxdepth 4 -name "AndroidManifest.xml" | head -n 1 || true)"
if [ -z "$MANIFEST" ]; then
  echo "ERR: No AndroidManifest.xml or Gradle build found in $PROJECT_DIR"
  exit 1
fi

AAPT2="$(find_tool aapt2)"
D8_BIN="$(find_tool d8)"
ZIPALIGN="$(find_tool zipalign)"
APKSIGNER="$(find_tool apksigner)"
ANDROID_JAR="$(find_android_jar)"

if [ -z "$AAPT2" ] || [ -z "$ZIPALIGN" ] || [ -z "$APKSIGNER" ] || [ -z "$ANDROID_JAR" ]; then
  echo "ERR: Offline Android SDK tools missing in $SDK_ROOT (need aapt2, d8, zipalign, apksigner, android.jar). Run setup_wizard_proot.sh while online once to cache."
  exit 1
fi

BUILD_TMP="$PROJECT_DIR/build/lilith_offline_apk"
rm -rf "$BUILD_TMP"
mkdir -p "$BUILD_TMP/compiled_res" "$BUILD_TMP/gen" "$BUILD_TMP/classes" "$BUILD_TMP/dex" "$BUILD_TMP/lib/arm64-v8a"

RES_DIR="$(cd "$(dirname "$MANIFEST")" && pwd)/res"
if [ -d "$RES_DIR" ]; then
  "$AAPT2" compile --dir "$RES_DIR" -o "$BUILD_TMP/res.zip"
  "$AAPT2" link -o "$BUILD_TMP/unaligned.apk" -I "$ANDROID_JAR" --manifest "$MANIFEST" --java "$BUILD_TMP/gen" -R "$BUILD_TMP/res.zip" --auto-add-overlay
else
  "$AAPT2" link -o "$BUILD_TMP/unaligned.apk" -I "$ANDROID_JAR" --manifest "$MANIFEST" --java "$BUILD_TMP/gen"
fi

mapfile -t JAVA_SRCS < <(find "$PROJECT_DIR" "$BUILD_TMP/gen" -type f -name "*.java" 2>/dev/null)
mapfile -t KT_SRCS < <(find "$PROJECT_DIR" -type f -name "*.kt" 2>/dev/null)

if [ "${#KT_SRCS[@]}" -gt 0 ] && command -v kotlinc >/dev/null 2>&1; then
  kotlinc -cp "$ANDROID_JAR" -d "$BUILD_TMP/classes" "${KT_SRCS[@]}" "${JAVA_SRCS[@]}"
fi
if [ "${#JAVA_SRCS[@]}" -gt 0 ]; then
  javac --release 11 -cp "$ANDROID_JAR:$BUILD_TMP/classes" -d "$BUILD_TMP/classes" "${JAVA_SRCS[@]}"
fi

mapfile -t CLASS_FILES < <(find "$BUILD_TMP/classes" -type f -name "*.class" 2>/dev/null)
if [ "${#CLASS_FILES[@]}" -gt 0 ]; then
  if [ -n "$D8_BIN" ]; then
    "$D8_BIN" --min-api 26 --lib "$ANDROID_JAR" --output "$BUILD_TMP/dex" "${CLASS_FILES[@]}"
  elif command -v dx >/dev/null 2>&1; then
    dx --dex --output="$BUILD_TMP/dex/classes.dex" "$BUILD_TMP/classes"
  else
    echo "ERR: Neither d8 nor dx found for bytecode->DEX translation"
    exit 1
  fi
fi

# Package optional prebuilt/local arm64 .so libs + classes.dex into unaligned APK
find "$PROJECT_DIR" -maxdepth 4 -type f -name "*.so" -exec cp -f {} "$BUILD_TMP/lib/arm64-v8a/" \; 2>/dev/null || true
(cd "$BUILD_TMP/dex" && [ -f classes.dex ] && zip -q -j "$BUILD_TMP/unaligned.apk" classes.dex || true)
if [ -n "$(ls -A "$BUILD_TMP/lib/arm64-v8a" 2>/dev/null)" ]; then
  (cd "$BUILD_TMP" && zip -q -r "$BUILD_TMP/unaligned.apk" lib)
fi

# Align APK (prefer 16 KB Android 15 alignment if zipalign supports -P 16)
if "$ZIPALIGN" -h 2>&1 | grep -q -- "-P "; then
  "$ZIPALIGN" -f -P 16 4 "$BUILD_TMP/unaligned.apk" "$BUILD_TMP/aligned.apk"
else
  "$ZIPALIGN" -f -p 4 "$BUILD_TMP/unaligned.apk" "$BUILD_TMP/aligned.apk"
fi

FINAL_APK="$OUT_DIR/${PROJ_NAME}_offline.apk"
"$APKSIGNER" sign --ks "$KS_PATH" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out "$FINAL_APK" "$BUILD_TMP/aligned.apk"
chmod 0644 "$FINAL_APK"
SHA="$(sha256sum "$FINAL_APK" | awk '{print $1}')"
echo "APK_OK path=$FINAL_APK pipeline=aapt2-direct sha256=$SHA"
