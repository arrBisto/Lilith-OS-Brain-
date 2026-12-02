# Lilith-OS Brain (Standalone C++20 Engine)

This repository contains **only the Lilith-OS Brain** runtime, designed to pair over Unix Domain Socket (NDJSON) with an external Agentic Harness repository.

## Architecture Overview
- **Core Engine (C++17/20)**: `llama.cpp` (`mmap` GGUF + 0.5B/3B speculative decoding), KV prefix caching, ARM big.LITTLE thread affinity with thermal override, `inja` Directive Engine, 3-attempt Loop Breaker, Computational Checkpointing, and NDJSON UDS Server.
- **Plugin & Extension VM (LuaJIT)**: Cordis-style `ctx` lifecycle fibers, `ctx.tab` dynamic UI schema emitter, `ctx.command` registry, and `libseccomp`-guarded ARM64 `.so` Native Extension Bridge.
- **Memory & Knowledge**: Short-Term KV Cache, Hippocampus `zstd` summarizer, SQLite Long-Term Memory, LMDB KV (Gotcha & Soul Matrix), `all-MiniLM-L6-v2` (Q8_0) hybrid RAG, and Shared Scratchpad.
- **Maths, Audio & Soul**: `ExprTK` + `mmap` Formula Grimoire + SymPy Proot bridge + SVG output; `mmap` Soul Matrix, Humanization Pre-Processor, punctuation-chunked `kokoro-82m` TTS + `Rubber Band`, and Whisper STT.
- **Sandboxed External Tools**: `morluto/rea` (Node.js/TS) and `storytold/craft-anything` (Rust `linux-aarch64` release binary) run **exclusively** inside Proot Kali Linux via LuaJIT CLI wrapper plugins and are never compiled into the C++/Kotlin APK.

## Harness <-> Brain UDS Contract
- **Abstract Namespace**: `@lilith_brain_uds` (checked first)
- **Filesystem Fallback**: `<app_files_dir>/lilith_brain.sock`
- **Protocol**: Newline-delimited UTF-8 JSON (`\n`) over `SOCK_STREAM`

## Build & Setup
1. Provision Proot Kali tools and Setup Wizard SDKs:
   ```bash
   bash scripts/setup_wizard_proot.sh
   ```
2. Configure and build the C++20 Brain binary:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j
   ```
3. Launch standalone Brain daemon (accepts optional `app_files_dir` fallback path):
   ```bash
   ./build/lilith_brain /data/user/0/com.lilith.os/files
   ```
