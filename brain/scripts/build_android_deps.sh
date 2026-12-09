#!/usr/bin/env bash
set -euo pipefail
trap 'echo "::error::build_android_deps.sh failed at line $LINENO: $BASH_COMMAND"' ERR

# Cross-compiles all third-party C/C++ dependencies for Android NDK (arm64-v8a, API 29, ROG Phone 5s / Snapdragon 888+ safe).
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BRAIN_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
COMPILED_DIR="$BRAIN_ROOT/third_party/compiled"
WIZARD_DIR="$BRAIN_ROOT/third_party/wizard"
SRC_CACHE="$WIZARD_DIR/_src"
BUILD_CACHE="$WIZARD_DIR/_build"
STAMP_DIR="$WIZARD_DIR/.stamps"
JOBS="$(nproc 2>/dev/null || echo 4)"

ANDROID_NDK_HOME="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-${ANDROID_NDK:-}}}"
if [ -z "$ANDROID_NDK_HOME" ] || [ ! -d "$ANDROID_NDK_HOME" ]; then
  echo "::error::ANDROID_NDK_HOME must point to Android NDK r27c"
  exit 1
fi

ANDROID_ABI="${ANDROID_ABI:-arm64-v8a}"
ANDROID_PLATFORM="${ANDROID_PLATFORM:-android-29}"
ANDROID_API="${ANDROID_PLATFORM#android-}"
LILITH_ARM_I8MM="${LILITH_ARM_I8MM:-OFF}"
LILITH_ENABLE_VULKAN="${LILITH_ENABLE_VULKAN:-ON}"
LILITH_ENABLE_WHISPER="${LILITH_ENABLE_WHISPER:-ON}"
LILITH_ENABLE_SHERPA_ONNX="${LILITH_ENABLE_SHERPA_ONNX:-ON}"
LILITH_ENABLE_SQLITE_VEC="${LILITH_ENABLE_SQLITE_VEC:-ON}"
LILITH_ENABLE_TREESITTER="${LILITH_ENABLE_TREESITTER:-ON}"

if [ -f "$WIZARD_DIR/lib/.deps_ready" ]; then
  echo "Lilith Android NDK deps already cached at $WIZARD_DIR (skipping build)."
  exit 0
fi

# Ensure host tools needed for OpenSSL, libseccomp & sherpa-onnx archives exist on Ubuntu CI runners
MISSING_PKGS=""
for tool in gperf bzip2 make unzip curl perl; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    MISSING_PKGS="$MISSING_PKGS $tool"
  fi
done
if [ -n "$MISSING_PKGS" ] && command -v sudo >/dev/null 2>&1; then
  sudo apt-get update -qq
  sudo apt-get install -y --no-install-recommends $MISSING_PKGS
fi

# GitHub ubuntu-latest ships CMake 4.0+, which drops compatibility with < 3.5 (e.g. oboe 1.9.3 uses 3.4.1)
export CMAKE_POLICY_VERSION_MINIMUM=3.5

TOOLCHAIN="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake"
NDK_BIN="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin"
SYSROOT="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/sysroot"
CC_TARGET="$NDK_BIN/aarch64-linux-android${ANDROID_API}-clang"
CXX_TARGET="$NDK_BIN/aarch64-linux-android${ANDROID_API}-clang++"
AR_TOOL="$NDK_BIN/llvm-ar"
RANLIB_TOOL="$NDK_BIN/llvm-ranlib"
STRIP_TOOL="$NDK_BIN/llvm-strip"

if [ "$LILITH_ARM_I8MM" = "ON" ]; then
  ARCH_FLAGS="-march=armv8.2-a+dotprod+fp16+i8mm -O3"
else
  ARCH_FLAGS="-march=armv8.2-a+dotprod+fp16 -O3"
fi

CMAKE_COMMON=(
  -G Ninja
  "-DCMAKE_TOOLCHAIN_FILE=$TOOLCHAIN"
  "-DANDROID_ABI=$ANDROID_ABI"
  "-DANDROID_PLATFORM=$ANDROID_PLATFORM"
  -DANDROID_STL=c++_static
  -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5
  "-DCMAKE_INSTALL_PREFIX=$WIZARD_DIR"
  "-DCMAKE_PREFIX_PATH=$WIZARD_DIR"
  -DCMAKE_FIND_PACKAGE_PREFER_CONFIG=ON
  -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH
  -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=BOTH
  -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=BOTH
  "-DCMAKE_C_FLAGS=$ARCH_FLAGS -fPIC -Wno-error"
  "-DCMAKE_CXX_FLAGS=$ARCH_FLAGS -fPIC -Wno-error"
)

mkdir -p "$COMPILED_DIR" "$WIZARD_DIR/include" "$WIZARD_DIR/lib/sherpa" "$SRC_CACHE" "$BUILD_CACHE" "$STAMP_DIR"

fetch_tgz() {
  local name="$1"
  local url="$2"
  local dest="$SRC_CACHE/$name"
  if [ -d "$dest" ] && [ -n "$(ls -A "$dest" 2>/dev/null)" ]; then
    return 0
  fi
  rm -rf "$dest"
  mkdir -p "$dest"
  local arc="/tmp/lilith_${name}.tar.gz"
  curl -fsSL --retry 3 "$url" -o "$arc"
  tar -xzf "$arc" -C "$dest" --strip-components=1
  rm -f "$arc"
}

fetch_zip() {
  local name="$1"
  local url="$2"
  local strip="$3"
  local dest="$SRC_CACHE/$name"
  if [ -d "$dest" ] && [ -n "$(ls -A "$dest" 2>/dev/null)" ]; then
    return 0
  fi
  rm -rf "$dest"
  mkdir -p "$dest"
  local arc="/tmp/lilith_${name}.zip"
  curl -fsSL --retry 3 "$url" -o "$arc"
  if [ "$strip" = "1" ]; then
    local tmpd="/tmp/lilith_unzip_${name}"
    rm -rf "$tmpd"
    unzip -q "$arc" -d "$tmpd"
    local top
    top="$(find "$tmpd" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
    cp -a "$top"/. "$dest"/
    rm -rf "$tmpd"
  else
    unzip -q "$arc" -d "$dest"
  fi
  rm -f "$arc"
}

done_mark() {
  [ -f "$STAMP_DIR/$1.done" ]
}

mark_done() {
  touch "$STAMP_DIR/$1.done"
}

echo "=== [1/6] Staging Header-Only C++ Libraries ==="
if ! done_mark headers; then
  fetch_tgz nlohmann_json "https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz"
  mkdir -p "$COMPILED_DIR/nlohmann_json/include"
  cp -a "$SRC_CACHE/nlohmann_json/include/." "$COMPILED_DIR/nlohmann_json/include/"

  fetch_tgz exprtk "https://github.com/ArashPartow/exprtk/archive/refs/heads/master.tar.gz"
  mkdir -p "$COMPILED_DIR/exprtk"
  cp -f "$SRC_CACHE/exprtk/exprtk.hpp" "$COMPILED_DIR/exprtk/"

  fetch_tgz dr_libs "https://github.com/mackron/dr_libs/archive/refs/heads/master.tar.gz"
  mkdir -p "$COMPILED_DIR/dr_libs"
  cp -f "$SRC_CACHE/dr_libs/dr_wav.h" "$COMPILED_DIR/dr_libs/"

  fetch_tgz eigen "https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz"
  mkdir -p "$COMPILED_DIR/eigen"
  cp -a "$SRC_CACHE/eigen/Eigen" "$COMPILED_DIR/eigen/"

  fetch_tgz glm "https://github.com/g-truc/glm/archive/refs/tags/1.0.1.tar.gz"
  mkdir -p "$COMPILED_DIR/glm/glm"
  cp -a "$SRC_CACHE/glm/glm/." "$COMPILED_DIR/glm/glm/"

  fetch_tgz tinygltf "https://github.com/syoyo/tinygltf/archive/refs/tags/v2.9.3.tar.gz"
  mkdir -p "$COMPILED_DIR/tinygltf"
  cp -f "$SRC_CACHE/tinygltf/tiny_gltf.h" "$SRC_CACHE/tinygltf/json.hpp" "$COMPILED_DIR/tinygltf/" 2>/dev/null || cp -f "$SRC_CACHE/tinygltf/tiny_gltf.h" "$COMPILED_DIR/tinygltf/"

  fetch_tgz valijson "https://github.com/tristanpenman/valijson/archive/refs/tags/v1.0.2.tar.gz"
  mkdir -p "$COMPILED_DIR/valijson/include"
  cp -a "$SRC_CACHE/valijson/include/." "$COMPILED_DIR/valijson/include/"

  fetch_tgz backward "https://github.com/bombela/backward-cpp/archive/refs/tags/v1.6.tar.gz"
  mkdir -p "$COMPILED_DIR/backward-cpp"
  cp -f "$SRC_CACHE/backward/backward.hpp" "$COMPILED_DIR/backward-cpp/"

  fetch_tgz inja "https://github.com/pantor/inja/archive/refs/tags/v3.4.0.tar.gz"
  mkdir -p "$COMPILED_DIR/inja/include"
  cp -a "$SRC_CACHE/inja/single_include/." "$COMPILED_DIR/inja/include/"

  fetch_tgz stb "https://github.com/nothings/stb/archive/refs/heads/master.tar.gz"
  mkdir -p "$COMPILED_DIR/stb"
  cp -f "$SRC_CACHE/stb/stb_image.h" "$SRC_CACHE/stb/stb_image_write.h" "$COMPILED_DIR/stb/"

  if [ "$LILITH_ENABLE_VULKAN" = "ON" ]; then
    fetch_tgz vulkan_headers "https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.3.295.tar.gz"
    fetch_tgz vulkan_hpp "https://github.com/KhronosGroup/Vulkan-Hpp/archive/refs/tags/v1.3.295.tar.gz"
    mkdir -p "$COMPILED_DIR/vulkan_include"
    cp -a "$SRC_CACHE/vulkan_headers/include/." "$COMPILED_DIR/vulkan_include/"
    cp -a "$SRC_CACHE/vulkan_hpp/vulkan/." "$COMPILED_DIR/vulkan_include/vulkan/"
  fi
  mark_done headers
fi

echo "=== [2/6] Building Single-TU C/C++ Static Libraries (miniz, sqlite3, sqlite-vec, lmdb, rubberband, tree-sitter) ==="
if ! done_mark single_tu; then
  fetch_zip miniz "https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip" 0
  mkdir -p "$COMPILED_DIR/miniz"
  cp -f "$SRC_CACHE/miniz/miniz.h" "$COMPILED_DIR/miniz/"
  "$CC_TARGET" $ARCH_FLAGS -O3 -fPIC -c "$SRC_CACHE/miniz/miniz.c" -o "$BUILD_CACHE/miniz.o"
  "$AR_TOOL" rcs "$WIZARD_DIR/lib/libminiz.a" "$BUILD_CACHE/miniz.o"

  fetch_zip sqlite3 "https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip" 1
  cp -f "$SRC_CACHE/sqlite3/sqlite3.h" "$SRC_CACHE/sqlite3/sqlite3ext.h" "$WIZARD_DIR/include/"
  "$CC_TARGET" $ARCH_FLAGS -O3 -fPIC -DSQLITE_ENABLE_FTS5 -DSQLITE_ENABLE_JSON1 -DSQLITE_THREADSAFE=1 -DHAVE_USLEEP=1     -c "$SRC_CACHE/sqlite3/sqlite3.c" -o "$BUILD_CACHE/sqlite3.o"
  "$AR_TOOL" rcs "$WIZARD_DIR/lib/libsqlite3.a" "$BUILD_CACHE/sqlite3.o"

  if [ "$LILITH_ENABLE_SQLITE_VEC" = "ON" ]; then
    mkdir -p "$SRC_CACHE/sqlite_vec"
    curl -fsSL --retry 3 "https://github.com/asg017/sqlite-vec/releases/download/v0.1.6/sqlite-vec-0.1.6-amalgamation.tar.gz" -o /tmp/sqlite_vec.tar.gz
    tar -xzf /tmp/sqlite_vec.tar.gz -C "$SRC_CACHE/sqlite_vec"
    rm -f /tmp/sqlite_vec.tar.gz
    cp -f "$SRC_CACHE/sqlite_vec/sqlite-vec.h" "$WIZARD_DIR/include/"
    "$CC_TARGET" $ARCH_FLAGS -O3 -fPIC -DSQLITE_CORE=1 -DSQLITE_VEC_STATIC=1 "-I$WIZARD_DIR/include"       -c "$SRC_CACHE/sqlite_vec/sqlite-vec.c" -o "$BUILD_CACHE/sqlite-vec.o"
    "$AR_TOOL" rcs "$WIZARD_DIR/lib/libsqlite_vec.a" "$BUILD_CACHE/sqlite-vec.o"
  fi

  fetch_tgz lmdb "https://github.com/LMDB/lmdb/archive/refs/tags/LMDB_0.9.33.tar.gz"
  cp -f "$SRC_CACHE/lmdb/libraries/liblmdb/lmdb.h" "$WIZARD_DIR/include/"
  "$CC_TARGET" $ARCH_FLAGS -O2 -fPIC -DANDROID -DMDB_USE_ROBUST=0 -Wno-error     -c "$SRC_CACHE/lmdb/libraries/liblmdb/mdb.c" -o "$BUILD_CACHE/mdb.o"
  "$CC_TARGET" $ARCH_FLAGS -O2 -fPIC -DANDROID -DMDB_USE_ROBUST=0 -Wno-error     -c "$SRC_CACHE/lmdb/libraries/liblmdb/midl.c" -o "$BUILD_CACHE/midl.o"
  "$AR_TOOL" rcs "$WIZARD_DIR/lib/liblmdb.a" "$BUILD_CACHE/mdb.o" "$BUILD_CACHE/midl.o"

  fetch_tgz rubberband "https://github.com/breakfastquay/rubberband/archive/refs/tags/v3.3.0.tar.gz"
  mkdir -p "$WIZARD_DIR/include/rubberband"
  cp -a "$SRC_CACHE/rubberband/rubberband/." "$WIZARD_DIR/include/rubberband/"
  "$CXX_TARGET" $ARCH_FLAGS -std=c++17 -O3 -fPIC -Wno-error     "-I$SRC_CACHE/rubberband" -c "$SRC_CACHE/rubberband/single/RubberBandSingle.cpp" -o "$BUILD_CACHE/rubberband.o"
  "$AR_TOOL" rcs "$WIZARD_DIR/lib/librubberband.a" "$BUILD_CACHE/rubberband.o"

  if [ "$LILITH_ENABLE_TREESITTER" = "ON" ]; then
    fetch_tgz tree_sitter "https://github.com/tree-sitter/tree-sitter/archive/refs/tags/v0.24.7.tar.gz"
    mkdir -p "$WIZARD_DIR/include/tree_sitter"
    cp -a "$SRC_CACHE/tree_sitter/lib/include/tree_sitter/." "$WIZARD_DIR/include/tree_sitter/"
    "$CC_TARGET" $ARCH_FLAGS -O3 -fPIC -Wno-error       "-I$SRC_CACHE/tree_sitter/lib/include" "-I$SRC_CACHE/tree_sitter/lib/src"       -c "$SRC_CACHE/tree_sitter/lib/src/lib.c" -o "$BUILD_CACHE/tree_sitter.o"
    "$AR_TOOL" rcs "$WIZARD_DIR/lib/libtree-sitter.a" "$BUILD_CACHE/tree_sitter.o"
  fi
  mark_done single_tu
fi

echo "=== [3/6] Building Core CMake Libraries (fmt, spdlog, mimalloc, zstd, re2, oboe) ==="
if ! done_mark core_cmake; then
  fetch_tgz fmt "https://github.com/fmtlib/fmt/archive/refs/tags/10.2.1.tar.gz"
  cmake -S "$SRC_CACHE/fmt" -B "$BUILD_CACHE/fmt" "${CMAKE_COMMON[@]}" -DFMT_TEST=OFF -DFMT_DOC=OFF -DBUILD_SHARED_LIBS=OFF
  cmake --build "$BUILD_CACHE/fmt" -j"$JOBS"
  cmake --install "$BUILD_CACHE/fmt"
  mkdir -p "$COMPILED_DIR/fmt/include"
  cp -a "$WIZARD_DIR/include/fmt" "$COMPILED_DIR/fmt/include/"

  fetch_tgz spdlog "https://github.com/gabime/spdlog/archive/refs/tags/v1.14.1.tar.gz"
  cmake -S "$SRC_CACHE/spdlog" -B "$BUILD_CACHE/spdlog" "${CMAKE_COMMON[@]}" -DSPDLOG_FMT_EXTERNAL=ON -DSPDLOG_BUILD_SHARED=OFF -DSPDLOG_BUILD_EXAMPLE=OFF -DSPDLOG_BUILD_TESTS=OFF
  cmake --build "$BUILD_CACHE/spdlog" -j"$JOBS"
  cmake --install "$BUILD_CACHE/spdlog"
  mkdir -p "$COMPILED_DIR/spdlog/include"
  cp -a "$WIZARD_DIR/include/spdlog" "$COMPILED_DIR/spdlog/include/"

  fetch_tgz mimalloc "https://github.com/microsoft/mimalloc/archive/refs/tags/v2.1.7.tar.gz"
  cmake -S "$SRC_CACHE/mimalloc" -B "$BUILD_CACHE/mimalloc" "${CMAKE_COMMON[@]}"     -DMI_BUILD_SHARED=OFF -DMI_BUILD_STATIC=ON -DMI_BUILD_OBJECT=OFF -DMI_BUILD_TESTS=OFF -DMI_OVERRIDE=OFF -DMI_INSTALL_TOPLEVEL=ON
  cmake --build "$BUILD_CACHE/mimalloc" -j"$JOBS"
  cmake --install "$BUILD_CACHE/mimalloc"
  [ -f "$WIZARD_DIR/lib/libmimalloc-static.a" ] && cp -f "$WIZARD_DIR/lib/libmimalloc-static.a" "$WIZARD_DIR/lib/libmimalloc.a" || true
  mkdir -p "$COMPILED_DIR/mimalloc/include"
  cp -f "$SRC_CACHE/mimalloc/include/mimalloc.h" "$COMPILED_DIR/mimalloc/include/"

  fetch_tgz zstd "https://github.com/facebook/zstd/archive/refs/tags/v1.5.6.tar.gz"
  cmake -S "$SRC_CACHE/zstd/build/cmake" -B "$BUILD_CACHE/zstd" "${CMAKE_COMMON[@]}"     -DZSTD_BUILD_PROGRAMS=OFF -DZSTD_BUILD_SHARED=OFF -DZSTD_BUILD_STATIC=ON -DZSTD_BUILD_TESTS=OFF
  cmake --build "$BUILD_CACHE/zstd" -j"$JOBS"
  cmake --install "$BUILD_CACHE/zstd"

  fetch_tgz re2 "https://github.com/google/re2/archive/refs/tags/2023-03-01.tar.gz"
  cmake -S "$SRC_CACHE/re2" -B "$BUILD_CACHE/re2" "${CMAKE_COMMON[@]}" -DRE2_BUILD_TESTING=OFF -DBUILD_SHARED_LIBS=OFF
  cmake --build "$BUILD_CACHE/re2" -j"$JOBS"
  cmake --install "$BUILD_CACHE/re2"

  fetch_tgz oboe "https://github.com/google/oboe/archive/refs/tags/1.9.3.tar.gz"
  cmake -S "$SRC_CACHE/oboe" -B "$BUILD_CACHE/oboe" "${CMAKE_COMMON[@]}" -DBUILD_SHARED_LIBS=OFF
  cmake --build "$BUILD_CACHE/oboe" -j"$JOBS"
  cmake --install "$BUILD_CACHE/oboe"
  [ -f "$WIZARD_DIR/lib/$ANDROID_ABI/liboboe.a" ] && cp -f "$WIZARD_DIR/lib/$ANDROID_ABI/liboboe.a" "$WIZARD_DIR/lib/liboboe.a" || true
  mark_done core_cmake
fi

echo "=== [4/6] Building Crypto, Network & Sandbox Stack (OpenSSL, curl, cpr, libsodium, libseccomp, LuaJIT) ==="
if ! done_mark net_sec; then
  fetch_tgz openssl "https://github.com/openssl/openssl/releases/download/openssl-3.3.2/openssl-3.3.2.tar.gz"
  (
    cd "$SRC_CACHE/openssl"
    export ANDROID_NDK_ROOT="$ANDROID_NDK_HOME"
    export PATH="$NDK_BIN:$PATH"
    ./Configure android-arm64 "-D__ANDROID_API__=$ANDROID_API" no-shared no-tests no-ui-console "--prefix=$WIZARD_DIR" --libdir=lib
    make -j"$JOBS" build_libs
    make install_sw
  )

  fetch_tgz curl "https://github.com/curl/curl/releases/download/curl-8_10_1/curl-8.10.1.tar.gz"
  cmake -S "$SRC_CACHE/curl" -B "$BUILD_CACHE/curl" "${CMAKE_COMMON[@]}"     "-DOPENSSL_ROOT_DIR=$WIZARD_DIR"     -DCURL_USE_OPENSSL=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_CURL_EXE=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF     -DENABLE_CURL_MANUAL=OFF -DCURL_ZLIB=ON -DHTTP_ONLY=ON -DUSE_LIBIDN2=OFF -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF     -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DBUILD_TESTING=OFF
  cmake --build "$BUILD_CACHE/curl" -j"$JOBS"
  cmake --install "$BUILD_CACHE/curl"

  fetch_tgz cpr "https://github.com/libcpr/cpr/archive/refs/tags/1.11.1.tar.gz"
  cmake -S "$SRC_CACHE/cpr" -B "$BUILD_CACHE/cpr" "${CMAKE_COMMON[@]}"     -DCPR_USE_SYSTEM_CURL=ON "-DCURL_DIR=$WIZARD_DIR/lib/cmake/CURL" "-DOPENSSL_ROOT_DIR=$WIZARD_DIR"     -DBUILD_SHARED_LIBS=OFF -DCPR_BUILD_TESTS=OFF -DCPR_ENABLE_SSL=ON
  cmake --build "$BUILD_CACHE/cpr" -j"$JOBS"
  cmake --install "$BUILD_CACHE/cpr"

  fetch_tgz libsodium "https://github.com/jedisct1/libsodium/releases/download/1.0.20-RELEASE/libsodium-1.0.20.tar.gz"
  mkdir -p "$BUILD_CACHE/libsodium"
  (
    cd "$BUILD_CACHE/libsodium"
    CC="$CC_TARGET" AR="$AR_TOOL" RANLIB="$RANLIB_TOOL" STRIP="$STRIP_TOOL"       CFLAGS="$ARCH_FLAGS -fPIC -Wno-error"       "$SRC_CACHE/libsodium/configure" --host=aarch64-linux-android "--prefix=$WIZARD_DIR" --enable-static --disable-shared --disable-pie
    make -j"$JOBS"
    make install
  )

  fetch_tgz libseccomp "https://github.com/seccomp/libseccomp/releases/download/v2.5.5/libseccomp-2.5.5.tar.gz"
  mkdir -p "$BUILD_CACHE/libseccomp"
  (
    cd "$BUILD_CACHE/libseccomp"
    CC="$CC_TARGET" AR="$AR_TOOL" RANLIB="$RANLIB_TOOL" STRIP="$STRIP_TOOL"       CFLAGS="$ARCH_FLAGS -fPIC -D__ANDROID_API__=$ANDROID_API -Wno-error"       "$SRC_CACHE/libseccomp/configure" --host=aarch64-linux-android "--prefix=$WIZARD_DIR" --enable-static --disable-shared --disable-python
    make -C include -j"$JOBS"
    make -C include install
    make -C src -j"$JOBS"
    make -C src install
  )

  fetch_tgz luajit "https://github.com/LuaJIT/LuaJIT/archive/refs/heads/v2.1.tar.gz"
  (
    cd "$SRC_CACHE/luajit"
    make -C src clean || true
    make -C src -j"$JOBS" amalg       HOST_CC="gcc -m64"       CROSS="$NDK_BIN/aarch64-linux-android${ANDROID_API}-"       TARGET_SYS=Linux       STATIC_CC="$CC_TARGET -fPIC"       DYNAMIC_CC="$CC_TARGET -fPIC"       TARGET_LD="$CC_TARGET"       TARGET_AR="$AR_TOOL rcus"       TARGET_STRIP="$STRIP_TOOL"       TARGET_CFLAGS="$ARCH_FLAGS"       BUILDMODE=static
    cp -f src/libluajit.a "$WIZARD_DIR/lib/libluajit-5.1.a"
    cp -f src/lua.h src/luaconf.h src/lualib.h src/lauxlib.h src/lua.hpp src/luajit.h "$WIZARD_DIR/include/"
  )
  mark_done net_sec
fi

echo "=== [5/6] Building AI Inference Stack (llama.cpp b6000 + ggml-vulkan + mtmd, whisper.cpp) ==="
if ! done_mark ai_ggml; then
  fetch_tgz llama "https://github.com/ggml-org/llama.cpp/archive/refs/tags/b6000.tar.gz"
  LLAMA_VULKAN_ARGS=()
  if [ "$LILITH_ENABLE_VULKAN" = "ON" ]; then
    LLAMA_VULKAN_ARGS=(
      -DGGML_VULKAN=ON
      "-DVulkan_INCLUDE_DIR=$COMPILED_DIR/vulkan_include"
      "-DVulkan_LIBRARY=$SYSROOT/usr/lib/aarch64-linux-android/${ANDROID_API}/libvulkan.so"
      "-DVulkan_GLSLC_EXECUTABLE=$ANDROID_NDK_HOME/shader-tools/linux-x86_64/glslc"
    )
  fi
  cmake -S "$SRC_CACHE/llama" -B "$BUILD_CACHE/llama" "${CMAKE_COMMON[@]}"     -DBUILD_SHARED_LIBS=OFF     -DLLAMA_BUILD_TOOLS=ON -DLLAMA_BUILD_COMMON=ON -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF -DLLAMA_BUILD_SERVER=OFF -DLLAMA_CURL=OFF     -DGGML_OPENMP=OFF -DGGML_NATIVE=OFF     "${LLAMA_VULKAN_ARGS[@]}"
  cmake --build "$BUILD_CACHE/llama" -j"$JOBS" --target llama mtmd
  cmake --install "$BUILD_CACHE/llama/ggml"
  cp -af "$SRC_CACHE/llama/include/." "$WIZARD_DIR/include/"
  cp -af "$SRC_CACHE/llama/ggml/include/." "$WIZARD_DIR/include/"
  cp -f "$SRC_CACHE/llama/tools/mtmd/mtmd.h" "$SRC_CACHE/llama/tools/mtmd/mtmd-helper.h" "$WIZARD_DIR/include/"
  find "$BUILD_CACHE/llama" -name "lib*.a" -exec cp -f {} "$WIZARD_DIR/lib/" \;

  if [ "$LILITH_ENABLE_WHISPER" = "ON" ]; then
    fetch_tgz whisper "https://github.com/ggml-org/whisper.cpp/archive/refs/tags/v1.7.6.tar.gz"
    cmake -S "$SRC_CACHE/whisper" -B "$BUILD_CACHE/whisper" "${CMAKE_COMMON[@]}"       -DBUILD_SHARED_LIBS=OFF -DWHISPER_USE_SYSTEM_GGML=ON -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_EXAMPLES=OFF -DWHISPER_BUILD_SERVER=OFF -DWHISPER_CURL=OFF -DGGML_OPENMP=OFF       "${LLAMA_VULKAN_ARGS[@]}"
    cmake --build "$BUILD_CACHE/whisper" -j"$JOBS" --target whisper
    cp -f "$SRC_CACHE/whisper/include/whisper.h" "$WIZARD_DIR/include/"
    find "$BUILD_CACHE/whisper" -name "libwhisper.a" -exec cp -f {} "$WIZARD_DIR/lib/" \;
  fi
  mark_done ai_ggml
fi

echo "=== [6/6] Building Offline Speech Stack (sherpa-onnx v1.12.23 + onnxruntime 1.17.1 static) ==="
if [ "$LILITH_ENABLE_SHERPA_ONNX" = "ON" ] && ! done_mark sherpa; then
  fetch_zip onnxruntime "https://github.com/csukuangfj/onnxruntime-libs/releases/download/v1.17.1/onnxruntime-android-arm64-v8a-static_lib-1.17.1.zip" 1
  export SHERPA_ONNXRUNTIME_LIB_DIR="$SRC_CACHE/onnxruntime/lib"
  export SHERPA_ONNXRUNTIME_INCLUDE_DIR="$SRC_CACHE/onnxruntime/include"

  fetch_tgz sherpa "https://github.com/k2-fsa/sherpa-onnx/archive/refs/tags/v1.12.23.tar.gz"
  SHERPA_LOG="$BUILD_CACHE/sherpa_build.log"
  rm -rf "$BUILD_CACHE/sherpa"
  if ! (
    cmake -S "$SRC_CACHE/sherpa" -B "$BUILD_CACHE/sherpa"       -G "Unix Makefiles"       "-DCMAKE_TOOLCHAIN_FILE=$TOOLCHAIN"       "-DANDROID_ABI=$ANDROID_ABI"       "-DANDROID_PLATFORM=$ANDROID_PLATFORM"       -DANDROID_STL=c++_static       -DCMAKE_BUILD_TYPE=Release       -DCMAKE_POLICY_VERSION_MINIMUM=3.5       -DCMAKE_POSITION_INDEPENDENT_CODE=ON       "-DCMAKE_INSTALL_PREFIX=$WIZARD_DIR/sherpa_prefix"       -DBUILD_SHARED_LIBS=OFF       -DSHERPA_ONNX_ENABLE_TTS=ON       -DSHERPA_ONNX_ENABLE_SPEAKER_DIARIZATION=ON       -DSHERPA_ONNX_ENABLE_BINARY=OFF       -DSHERPA_ONNX_ENABLE_WEBSOCKET=OFF       -DBUILD_PIPER_PHONMIZE_EXE=OFF -DBUILD_PIPER_PHONMIZE_TESTS=OFF       -DBUILD_ESPEAK_NG_EXE=OFF -DBUILD_ESPEAK_NG_TESTS=OFF       -DSHERPA_ONNX_ENABLE_PYTHON=OFF -DSHERPA_ONNX_ENABLE_TESTS=OFF -DSHERPA_ONNX_ENABLE_CHECK=OFF -DSHERPA_ONNX_ENABLE_PORTAUDIO=OFF       -DSHERPA_ONNX_ENABLE_JNI=OFF -DSHERPA_ONNX_ENABLE_C_API=ON -DSHERPA_ONNX_LINK_LIBSTDCPP_STATICALLY=OFF       -DSHERPA_ONNX_ENABLE_RKNN=OFF -DSHERPA_ONNX_ENABLE_QNN=OFF &&     cmake --build "$BUILD_CACHE/sherpa" -j"$JOBS" --target sherpa-onnx-c-api
  ) >"$SHERPA_LOG" 2>&1; then
    cat "$SHERPA_LOG"
    ERR_SNIPPET="$(grep -iE 'error:|fatal error|CMake Error|undefined|FAILED' "$SHERPA_LOG" | tail -n 10 | tr -s '[:space:]' ' ')"
    [ -z "$ERR_SNIPPET" ] && ERR_SNIPPET="$(tail -n 15 "$SHERPA_LOG" | tr -s '[:space:]' ' ')"
    echo "::error::sherpa-onnx build failed: $ERR_SNIPPET"
    exit 1
  fi
  tail -n 15 "$SHERPA_LOG"
  cmake --install "$BUILD_CACHE/sherpa" || true

  mkdir -p "$WIZARD_DIR/include/sherpa-onnx/c-api"
  cp -f "$SRC_CACHE/sherpa/sherpa-onnx/c-api/c-api.h" "$WIZARD_DIR/include/sherpa-onnx/c-api/"
  find "$BUILD_CACHE/sherpa" -name "lib*.a" -exec cp -f {} "$WIZARD_DIR/lib/sherpa/" \;
  cp -f "$SHERPA_ONNXRUNTIME_LIB_DIR/libonnxruntime.a" "$WIZARD_DIR/lib/sherpa/"
  mark_done sherpa
fi

# Clean intermediate build trees if CI cache is being packed to save space
rm -rf "$SRC_CACHE" "$BUILD_CACHE" "$WIZARD_DIR/sherpa_prefix"
touch "$WIZARD_DIR/lib/.deps_ready"
echo "All Android NDK ($ANDROID_ABI / $ANDROID_PLATFORM) Brain dependencies ready in $WIZARD_DIR."
