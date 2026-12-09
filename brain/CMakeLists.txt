cmake_minimum_required(VERSION 3.24)
if(NOT DEFINED ANDROID_STL)
  set(ANDROID_STL "c++_static" CACHE STRING "Static libc++ STL for standalone Android PIE execution")
endif()
project(lilith_cpp_brain VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ARM64 optimization flags for big.LITTLE mobile targets (keep baseline armv8.2-a+dotprod+fp16 to prevent SIGILL on older/midrange SoCs such as Snapdragon 888+)
option(LILITH_ARM_I8MM "Enable ARMv8.6 i8mm + KleidiAI fast Q4 matrix kernels (only enable on Cortex-A510/X2+ targets)" OFF)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  if(LILITH_ARM_I8MM)
    add_compile_options(-march=armv8.2-a+dotprod+fp16+i8mm -O3 -fno-omit-frame-pointer -ffunction-sections -fdata-sections)
  else()
    add_compile_options(-march=armv8.2-a+dotprod+fp16 -O3 -fno-omit-frame-pointer -ffunction-sections -fdata-sections)
  endif()
endif()

# External dependencies fetched by build_android_deps.sh / Setup Wizard into third_party/wizard
set(LILITH_WIZARD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wizard" CACHE PATH "Setup Wizard SDK root")
set(LILITH_COMPILED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled" CACHE PATH "Compiled / header-only third-party root")

option(LILITH_ANDROID_EXEC_SO "Output executable PIE binary as liblilith_brain.so for Android nativeLibraryDir" OFF)
option(LILITH_AUTO_FETCH_DEPS "Automatically fetch & cross-compile missing Android NDK dependencies via scripts/build_android_deps.sh" ON)

option(LILITH_ENABLE_SD "Link stable-diffusion.cpp for offline GGUF image synthesis (when OFF, uses /opt/lilith/bin/sd fallback)" OFF)
option(LILITH_ENABLE_MTMD "Link llama.cpp libmtmd for multimodal mmproj screenshot & image encoding" ON)
option(LILITH_ENABLE_WHISPER "Link whisper.cpp for offline ARM64 STT + cadence prosody extraction" ON)
option(LILITH_ENABLE_SHERPA_ONNX "Link sherpa-onnx C-API for streaming Kokoro-82m TTS & Silero VAD barge-in" ON)
option(LILITH_ENABLE_SQLITE_VEC "Enable sqlite-vec vector extension alongside SQLite FTS5" ON)
option(LILITH_ENABLE_TREESITTER "Link tree-sitter + AST grammars for coding/project workspace RAG" ON)
option(LILITH_ENABLE_VULKAN "Enable ggml-vulkan mobile GPU offload" ON)
option(LILITH_ENABLE_OPENCL "Enable ggml-opencl Adreno GPU offload" OFF)

if(ANDROID AND LILITH_AUTO_FETCH_DEPS AND NOT EXISTS "${LILITH_WIZARD_DIR}/lib/.deps_ready")
  message(STATUS "Lilith-OS Brain: bootstrapping Android NDK third-party SDKs via scripts/build_android_deps.sh...")
  set(_lilith_ndk "${ANDROID_NDK}")
  if(NOT _lilith_ndk)
    set(_lilith_ndk "$ENV{ANDROID_NDK_HOME}")
  endif()
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E env
      "ANDROID_NDK_HOME=${_lilith_ndk}"
      "ANDROID_ABI=${ANDROID_ABI}"
      "ANDROID_PLATFORM=${ANDROID_PLATFORM}"
      "LILITH_ARM_I8MM=${LILITH_ARM_I8MM}"
      "LILITH_ENABLE_VULKAN=${LILITH_ENABLE_VULKAN}"
      "LILITH_ENABLE_WHISPER=${LILITH_ENABLE_WHISPER}"
      "LILITH_ENABLE_SHERPA_ONNX=${LILITH_ENABLE_SHERPA_ONNX}"
      "LILITH_ENABLE_SQLITE_VEC=${LILITH_ENABLE_SQLITE_VEC}"
      "LILITH_ENABLE_TREESITTER=${LILITH_ENABLE_TREESITTER}"
      bash "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build_android_deps.sh"
    RESULT_VARIABLE _lilith_deps_rc
  )
  if(NOT _lilith_deps_rc EQUAL 0)
    message(FATAL_ERROR "scripts/build_android_deps.sh failed with exit code ${_lilith_deps_rc}")
  endif()
endif()

list(PREPEND CMAKE_PREFIX_PATH "${LILITH_WIZARD_DIR}")
list(APPEND CMAKE_FIND_ROOT_PATH "${LILITH_WIZARD_DIR}")
set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ON)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(OPENSSL_ROOT_DIR "${LILITH_WIZARD_DIR}")
set(CURL_DIR "${LILITH_WIZARD_DIR}/lib/cmake/CURL")

add_executable(lilith_brain
  src/main.cpp
  src/uds_server.cpp
  src/brain_engine.cpp
  src/memory_rag.cpp
  src/lua_cordis_vm.cpp
  src/maths_physics.cpp
  src/audio_soul.cpp
)

if(LILITH_ANDROID_EXEC_SO)
  set_target_properties(lilith_brain PROPERTIES
    OUTPUT_NAME "lilith_brain"
    PREFIX "lib"
    SUFFIX ".so"
  )
  target_compile_options(lilith_brain PRIVATE -fPIE)
  target_link_options(lilith_brain PRIVATE -pie -Wl,--gc-sections)
endif()

if(ANDROID AND CMAKE_STRIP AND CMAKE_BUILD_TYPE STREQUAL "Release")
  add_custom_command(TARGET lilith_brain POST_BUILD
    COMMAND "${CMAKE_STRIP}" --strip-unneeded "$<TARGET_FILE:lilith_brain>"
    COMMENT "Stripping debug symbols from Android liblilith_brain.so"
  )
endif()

target_include_directories(lilith_brain PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${LILITH_COMPILED_DIR}/nlohmann_json/include
  ${LILITH_COMPILED_DIR}/exprtk
  ${LILITH_COMPILED_DIR}/dr_libs
  ${LILITH_COMPILED_DIR}/eigen
  ${LILITH_COMPILED_DIR}/spdlog/include
  ${LILITH_COMPILED_DIR}/fmt/include
  ${LILITH_COMPILED_DIR}/mimalloc/include
  ${LILITH_COMPILED_DIR}/glm
  ${LILITH_COMPILED_DIR}/miniz
  ${LILITH_COMPILED_DIR}/tinygltf
  ${LILITH_COMPILED_DIR}/valijson/include
  ${LILITH_COMPILED_DIR}/backward-cpp
  ${LILITH_COMPILED_DIR}/inja/include
  ${LILITH_COMPILED_DIR}/stb
  ${LILITH_WIZARD_DIR}/include
)

find_package(Threads REQUIRED)
find_package(OpenSSL QUIET)
find_package(fmt CONFIG QUIET)
find_package(spdlog CONFIG QUIET)
find_package(re2 CONFIG QUIET)
find_package(CURL CONFIG QUIET)
find_package(cpr CONFIG QUIET)

function(lilith_import_static target_name lib_filename)
  if(TARGET ${target_name})
    return()
  endif()
  set(_lib_path "${LILITH_WIZARD_DIR}/lib/${lib_filename}")
  if(EXISTS "${_lib_path}")
    add_library(${target_name} STATIC IMPORTED GLOBAL)
    set_target_properties(${target_name} PROPERTIES
      IMPORTED_LOCATION "${_lib_path}"
    )
  endif()
endfunction()

lilith_import_static(mimalloc libmimalloc.a)
lilith_import_static(mimalloc-static libmimalloc-static.a)
lilith_import_static(miniz libminiz.a)
lilith_import_static(llama libllama.a)
lilith_import_static(mtmd libmtmd.a)
lilith_import_static(ggml libggml.a)
lilith_import_static(ggml-base libggml-base.a)
lilith_import_static(ggml-cpu libggml-cpu.a)
lilith_import_static(ggml-vulkan libggml-vulkan.a)
lilith_import_static(ggml-opencl libggml-opencl.a)
lilith_import_static(luajit-5.1 libluajit-5.1.a)
lilith_import_static(sqlite3 libsqlite3.a)
lilith_import_static(sqlite_vec libsqlite_vec.a)
lilith_import_static(lmdb liblmdb.a)
lilith_import_static(sodium libsodium.a)
lilith_import_static(zstd libzstd.a)
lilith_import_static(oboe::oboe liboboe.a)
lilith_import_static(rubberband librubberband.a)
lilith_import_static(seccomp libseccomp.a)
lilith_import_static(tree-sitter libtree-sitter.a)
lilith_import_static(whisper libwhisper.a)
lilith_import_static(re2::re2 libre2.a)
lilith_import_static(fmt::fmt libfmt.a)
lilith_import_static(spdlog::spdlog libspdlog.a)

if(TARGET mimalloc-static AND NOT TARGET mimalloc)
  add_library(mimalloc ALIAS mimalloc-static)
endif()

# Core libraries linked into liblilith_brain.so (REA & Craft Anything run strictly inside Proot via LuaJIT)
if(TARGET mimalloc)
  target_link_libraries(lilith_brain PRIVATE mimalloc)
endif()
if(TARGET fmt::fmt)
  target_link_libraries(lilith_brain PRIVATE fmt::fmt)
endif()
if(TARGET spdlog::spdlog)
  target_link_libraries(lilith_brain PRIVATE spdlog::spdlog)
endif()

target_link_libraries(lilith_brain PRIVATE
  miniz
  luajit-5.1
  sqlite3
  lmdb
  sodium
  zstd
  oboe::oboe
  rubberband
  seccomp
  re2::re2
)

if(TARGET cpr::cpr)
  target_link_libraries(lilith_brain PRIVATE cpr::cpr)
elseif(EXISTS "${LILITH_WIZARD_DIR}/lib/libcpr.a")
  target_link_libraries(lilith_brain PRIVATE "${LILITH_WIZARD_DIR}/lib/libcpr.a")
endif()
if(TARGET CURL::libcurl)
  target_link_libraries(lilith_brain PRIVATE CURL::libcurl)
elseif(EXISTS "${LILITH_WIZARD_DIR}/lib/libcurl.a")
  target_link_libraries(lilith_brain PRIVATE "${LILITH_WIZARD_DIR}/lib/libcurl.a")
endif()

if(OpenSSL_FOUND)
  target_compile_definitions(lilith_brain PRIVATE LILITH_HAS_OPENSSL=1)
  target_link_libraries(lilith_brain PRIVATE OpenSSL::SSL OpenSSL::Crypto)
endif()

if(LILITH_ENABLE_MTMD AND TARGET mtmd)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_MTMD=1 LILITH_HAS_MTMD_LINKED=1)
  target_link_libraries(lilith_brain PRIVATE mtmd)
endif()

if(LILITH_ENABLE_WHISPER AND TARGET whisper)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_WHISPER=1)
  target_link_libraries(lilith_brain PRIVATE whisper)
endif()

target_link_libraries(lilith_brain PRIVATE llama)
if(LILITH_ENABLE_VULKAN AND TARGET ggml-vulkan)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_VULKAN=1)
  target_link_libraries(lilith_brain PRIVATE ggml-vulkan)
endif()
if(LILITH_ENABLE_OPENCL AND TARGET ggml-opencl)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_OPENCL=1)
  target_link_libraries(lilith_brain PRIVATE ggml-opencl)
endif()
if(TARGET ggml)
  target_link_libraries(lilith_brain PRIVATE ggml)
endif()
if(TARGET ggml-cpu)
  target_link_libraries(lilith_brain PRIVATE ggml-cpu)
endif()
if(TARGET ggml-base)
  target_link_libraries(lilith_brain PRIVATE ggml-base)
endif()

if(LILITH_ENABLE_SHERPA_ONNX)
  file(GLOB LILITH_SHERPA_LIBS "${LILITH_WIZARD_DIR}/lib/sherpa/*.a")
  if(LILITH_SHERPA_LIBS)
    target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_SHERPA_ONNX=1)
    target_link_libraries(lilith_brain PRIVATE -Wl,--start-group ${LILITH_SHERPA_LIBS} -Wl,--end-group)
  endif()
endif()

if(LILITH_ENABLE_SQLITE_VEC AND TARGET sqlite_vec)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_SQLITE_VEC=1 SQLITE_CORE=1 SQLITE_VEC_STATIC=1)
  target_link_libraries(lilith_brain PRIVATE sqlite_vec)
endif()

if(LILITH_ENABLE_TREESITTER AND TARGET tree-sitter)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_TREESITTER=1)
  target_link_libraries(lilith_brain PRIVATE tree-sitter)
endif()

if(LILITH_ENABLE_SD AND TARGET stable-diffusion)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_SD=1)
  target_link_libraries(lilith_brain PRIVATE stable-diffusion)
endif()

if(ANDROID)
  target_link_libraries(lilith_brain PRIVATE android log OpenSLES aaudio z dl m Threads::Threads)
  if(LILITH_ENABLE_VULKAN)
    target_link_libraries(lilith_brain PRIVATE vulkan)
  endif()
else()
  target_link_libraries(lilith_brain PRIVATE z dl m Threads::Threads)
endif()
