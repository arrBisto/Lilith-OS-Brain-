cmake_minimum_required(VERSION 3.24)
project(lilith_cpp_brain VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ARM64 optimization flags for big.LITTLE mobile targets & KleidiAI/dotprod kernels
option(LILITH_ARM_I8MM "Enable ARMv8.6 i8mm + KleidiAI fast Q4 matrix kernels" ON)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  if(LILITH_ARM_I8MM)
    add_compile_options(-march=armv8.2-a+dotprod+fp16+i8mm -O3 -fno-omit-frame-pointer)
  else()
    add_compile_options(-march=armv8.2-a+dotprod+fp16 -O3 -fno-omit-frame-pointer)
  endif()
endif()

# External dependencies fetched by Setup Wizard into third_party/wizard
set(LILITH_WIZARD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wizard" CACHE PATH "Setup Wizard SDK root")

add_executable(lilith_brain
  src/main.cpp
  src/uds_server.cpp
  src/brain_engine.cpp
  src/memory_rag.cpp
  src/lua_cordis_vm.cpp
  src/maths_physics.cpp
  src/audio_soul.cpp
)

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
  ${LILITH_WIZARD_DIR}/include
)

option(LILITH_ENABLE_SD "Link stable-diffusion.cpp for offline GGUF image synthesis (SD 1.5 / AnythingV5)" ON)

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

if(LILITH_ENABLE_SD)
  target_compile_definitions(lilith_brain PRIVATE LILITH_ENABLE_SD=1)
  target_link_libraries(lilith_brain PRIVATE stable-diffusion)
endif()
