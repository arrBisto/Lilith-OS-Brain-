cmake_minimum_required(VERSION 3.24)
project(lilith_cpp_brain VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ARM64 optimization flags for big.LITTLE mobile targets (keep baseline armv8.2-a+dotprod+fp16 to prevent SIGILL on older/midrange SoCs)
option(LILITH_ARM_I8MM "Enable ARMv8.6 i8mm + KleidiAI fast Q4 matrix kernels (only enable on Cortex-A510/X2+ targets)" OFF)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  if(LILITH_ARM_I8MM)
    add_compile_options(-march=armv8.2-a+dotprod+fp16+i8mm -O3 -fno-omit-frame-pointer)
  else()
    add_compile_options(-march=armv8.2-a+dotprod+fp16 -O3 -fno-omit-frame-pointer)
  endif()
endif()

# External dependencies fetched by Setup Wizard into third_party/wizard
set(LILITH_WIZARD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wizard" CACHE PATH "Setup Wizard SDK root")

option(LILITH_ANDROID_EXEC_SO "Output executable PIE binary as liblilith_brain.so for Android nativeLibraryDir" OFF)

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
  target_link_options(lilith_brain PRIVATE -pie)
endif()

target_include_directories(lilith_brain PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/nlohmann_json/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/exprtk
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/dr_libs
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/spdlog/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/fmt/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/mimalloc/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/glm
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/miniz
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/tinygltf
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/valijson/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/backward-cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/inja/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/stb
  ${LILITH_WIZARD_DIR}/include
)

option(LILITH_ENABLE_SD "Link stable-diffusion.cpp for offline GGUF image synthesis (SD 1.5 / AnythingV5)" ON)
option(LILITH_ENABLE_MTMD "Link llama.cpp libmtmd for multimodal mmproj screenshot & image encoding" ON)
option(LILITH_ENABLE_WHISPER "Link whisper.cpp for offline ARM64 STT + cadence prosody extraction" ON)
option(LILITH_ENABLE_SHERPA_ONNX "Link sherpa-onnx C-API for streaming Kokoro-82m TTS & Silero VAD barge-in" ON)
option(LILITH_ENABLE_SQLITE_VEC "Enable sqlite-vec vector extension alongside SQLite FTS5" ON)
option(LILITH_ENABLE_TREESITTER "Link tree-sitter + AST grammars for coding/project workspace RAG" ON)
option(LILITH_ENABLE_VULKAN "Enable ggml-vulkan mobile GPU offload" ON)
option(LILITH_ENABLE_OPENCL "Enable ggml-opencl Adreno GPU offload" OFF)

find_package(OpenSSL QUIET)

# Note: REA (Node.js/TS) and Craft Anything (Rust) are NEVER compiled into this target.
# They execute exclusively inside the Proot Kali Linux sandbox via LuaJIT CLI wrappers.
target_link_libraries(lilith_brain PRIVATE
  mimalloc
  fmt::fmt
  spdlog::spdlog
  llama
  luajit-5.1
  sqlite3
  lmdb
  sodium
  cpr::cpr
  re2::re2
  zstd
  zip
  oboe::oboe
  rubberband
  seccomp
  git2
  uv
  dl
  pthread
)

if(OpenSSL_FOUND)
  target_compile_definitions(lilith_brain PRIVATE LILITH_HAS_OPENSSL=1)
  target_link_libraries(lilith_brain PRIVATE OpenSSL::SSL OpenSSL::Crypto)
endif()

if(LILITH_ENABLE_SD)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_SD=1)
  target_link_libraries(lilith_brain PRIVATE stable-diffusion)
endif()

if(LILITH_ENABLE_MTMD)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_MTMD=1)
  if(TARGET mtmd)
    target_link_libraries(lilith_brain PRIVATE mtmd)
  endif()
endif()

if(LILITH_ENABLE_WHISPER)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_WHISPER=1)
  if(TARGET whisper)
    target_link_libraries(lilith_brain PRIVATE whisper)
  endif()
endif()

if(LILITH_ENABLE_SHERPA_ONNX)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_SHERPA_ONNX=1)
  if(TARGET sherpa-onnx-c-api)
    target_link_libraries(lilith_brain PRIVATE sherpa-onnx-c-api)
  endif()
endif()

if(LILITH_ENABLE_SQLITE_VEC)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_SQLITE_VEC=1)
  if(TARGET sqlite_vec)
    target_link_libraries(lilith_brain PRIVATE sqlite_vec)
  endif()
endif()

if(LILITH_ENABLE_TREESITTER)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_TREESITTER=1)
  if(TARGET tree-sitter)
    target_link_libraries(lilith_brain PRIVATE tree-sitter)
  endif()
endif()

if(LILITH_ENABLE_VULKAN)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_VULKAN=1)
  if(TARGET ggml-vulkan)
    target_link_libraries(lilith_brain PRIVATE ggml-vulkan)
  endif()
endif()

if(LILITH_ENABLE_OPENCL)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_OPENCL=1)
  if(TARGET ggml-opencl)
    target_link_libraries(lilith_brain PRIVATE ggml-opencl)
  endif()
endif()
