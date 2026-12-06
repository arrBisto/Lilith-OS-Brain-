import { GotchaEntry, LockedLibrary, RagSnippet, SubsystemSpec } from '../types/lilith';

export const SUBSYSTEMS: SubsystemSpec[] = [
  {
    id: 'inference',
    index: '01',
    title: 'Core Inference & Speed',
    layer: 'Core Runtime',
    summary:
      'C++20 llama.cpp core with zero-copy mmap GGUF loading, RAM & draft LCP KV prefix reuse, batched K=4 speculative decoding, top_k(40)+min_p sampling, persistent TLS keep-alive SSE sessions, GBNF JSON grammar, libmtmd vision, Vulkan/OpenCL offload, and ARM big.LITTLE affinity.',
    components: [
      'RAM & Draft LCP KV Reuse',
      'Batched K=4 Speculative Decoder',
      'top_k(40) + min_p Sampler Chain',
      'OnlineSessionPool TLS Keep-Alive',
      'Vulkan / OpenCL GPU Offload',
    ],
    constraints: ['Reuse RAM & draft KV prefixes via llama_memory_seq_rm', 'Skip heavy disk RAG in avatar_chat fast-path', 'Warm verifier & 0.5B draft mmaps on VOICE_PREWARM'],
    targetSection: 'scaffold',
  },
  {
    id: 'memory',
    index: '02',
    title: 'Memory, Knowledge & Self-Improvement',
    layer: 'Memory & Knowledge',
    summary:
      'Three-tier Biological Memory: sliding in-RAM ShortTermMemoryBuffer with idle session pruning, zstd-backed Hippocampus self-healing sleep consolidation (SQLite quick_check, FTS5/vec0 repair, LMDB stale reader cleanup, WAL/KV pruning, mimalloc collection, wake warmup), and SQLite FTS5 BM25 + 384-d sqlite-vec RRF hybrid recall.',
    components: ['ShortTermMemoryBuffer (RAM)', 'SQLite FTS5 + 384-d RRF Hybrid', 'Self-Healing Sleep Consolidator', 'Tree-sitter AST Workspace RAG', 'LMDB Gotcha KV'],
    constraints: ['Run PRAGMA quick_check & FTS5/vec0 repair in idle sleep', 'Clear stale LMDB reader locks and prune >256MB KV caches', 'Re-warm Grimoire, Soul Matrix, and WAL buffers on wake'],
    targetSection: 'memory',
  },
  {
    id: 'plugins',
    index: '03',
    title: 'Plugin & Tool Ecosystem (REA & Craft)',
    layer: 'Plugins & Sandbox',
    summary:
      'Cordis-inspired LuaJIT VM with lifecycle fibers, reactive dependencies, ctx.maths solver/signer/decryption/RE/converter hooks, ARM64 .so Native Extension Bridge, lazy 28-skill EL4CTEO Blender headless runner (two-stage RAG + LIST_SKILLS catalog, zero MCP daemon RAM), Offline APK Builder (Gradle --offline / AAPT2+d8+apksigner), and Proot Kali CLI wrappers for REA and Craft Anything.',
    components: ['Cordis LuaJIT VM', 'Lazy 28-Skill Blender Runner', 'Offline APK Builder', 'Universal File Converter', 'ARM64 .so Bridge', 'REA & Craft Proot Wrappers'],
    constraints: ['Never run live Blender MCP daemon or compile Node/Gradle/Rust into APK', 'Hydrate only 1-2 matched SKILL.md files lazily per turn', 'Expose fast C++ sign/verify/ARM64/struct/CRC/convert hooks via ctx.maths'],
    targetSection: 'plugins',
  },
  {
    id: 'maths',
    index: '04',
    title: 'Maths, Crypto, RE & Converter Engine',
    layer: 'Memory & Knowledge',
    summary:
      'mmap Symbol Grimoire, ExprTK + Brent/Eigen solvers, BigUInt CRT/Pollard-Rho, Ed25519/X25519/OpenSSL PEM Key Signer & Sealed-Box/Keystore Decryption, ELF64/PE VA<->FO & 16KB align, native ARM64 + Capstone disassembly, Struct/Fixed-Point/CRC/LCG/VLSM/ReDoS tools, native <20ms File Converter (stb_image/miniz/dr_wav/CSV-JSON + Proot Pillow/ffmpeg/pandoc/Blender), and <15ms warm Proot SymPy/Z3/gmpy2/Capstone daemon.',
    components: ['Ed25519 / PEM Signer & Key Decryptor', 'ELF/PE VA<->FO & ARM64/Capstone', 'Struct, Fixed-Point & CRC/LCG Solvers', 'Native + Proot File Converter', 'Warm SymPy/Z3/gmpy2/Capstone Daemon'],
    constraints: ['Wipe private key buffers via sodium_memzero / OPENSSL_cleanse', 'Route image/WAV/CSV conversions natively in <20ms before Proot fallback', 'Verify ELF 16KB align, structs, CRCs & signatures in <1ms'],
    targetSection: 'labs',
  },
  {
    id: 'audio-soul',
    index: '05',
    title: 'Audio, Personality & Soul Matrix',
    layer: 'Cognition & Swarm',
    summary:
      'mmap Soul Matrix with emotional decay, user mood mirroring, unrestricted Avatar tab banter, Humanization Pre-Processor, whisper.cpp offline STT + prosody, Silero VAD barge-in, and async VoiceClauseStreamer (4-word first flush) feeding sherpa-onnx kokoro-82m + Rubber Band.',
    components: ['mmap Soul Matrix (40 Emotions)', 'Async VoiceClauseStreamer (4-Word)', 'Silero VAD Barge-In', 'sherpa-onnx Kokoro TTS', 'Rubber Band Pitch/Tempo'],
    constraints: ['Dispatch TTS clauses on worker thread without blocking decode', 'Unlock all 40 Soul traits exclusively in avatar_chat', 'Trigger Silero VAD barge-in interrupt without lag'],
    targetSection: 'labs',
  },
  {
    id: 'api-uds',
    index: '06',
    title: 'API & Network Management',
    layer: 'Core Runtime',
    summary:
      'SOCK_STREAM NDJSON UDS server paired with an OpenSSL-backed Cloud SSE Router (Gemini, OpenAI, Anthropic, Groq, OpenRouter, DeepSeek) featuring Android CA cert resolution, Blind Vault keys, and offline GGUF Failover.',
    components: ['NDJSON UDS Server', 'Online Cloud SSE Router', 'OpenSSL Android CA Bundle', 'Blind Vault Client', 'Offline Failover Guard'],
    constraints: ['Never persist Vault secrets to SQLite/LMDB', 'Resolve Android system/Mozilla CA bundle for TLS', 'Fallback seamlessly to local Dolphin 3B on Failover/Hybrid'],
    targetSection: 'uds-harness',
  },
  {
    id: 'swarm',
    index: '07',
    title: 'Swarm Mode',
    layer: 'Cognition & Swarm',
    summary:
      'Four coordinated execution topologies: Relay Swarm (single offline model in RAM sequentially), Parallel Online Swarm, Hybrid Swarm (local orchestrator + cloud workers), and Failover Swarm.',
    components: ['Relay Swarm (Offline)', 'Parallel Online Swarm', 'Hybrid Orchestrator', 'Failover Router'],
    constraints: ['Unload previous model mmap before loading next Relay bot', 'Share context exclusively via Scratchpad blackboard', 'Snapshot progress on each bot handoff'],
    targetSection: 'labs',
  },
  {
    id: 'sandbox-qa',
    index: '08',
    title: 'Sandbox Execution & Quality Assurance',
    layer: 'Plugins & Sandbox',
    summary:
      'Fire-and-forget asynchronous sandbox execution inside Proot Kali Linux paired with Semgrep, clang-tidy, gdb crash triage, and Red Team auditing via Nmap and SQLmap.',
    components: ['Async Task Runner', 'Semgrep & clang-tidy', 'gdb Backtrace Extractor', 'Kali Nmap / SQLmap'],
    constraints: ['Enforce libseccomp syscalls on native extensions', 'Route untrusted binaries strictly to Proot Kali', 'Convert QA diagnostics into Gotcha List candidates'],
    targetSection: 'plugins',
  },
  {
    id: 'lifecycle',
    index: '09',
    title: 'Task Lifecycle & Black Box',
    layer: 'Core Runtime',
    summary:
      'Deterministic event stream (TASK_STARTED, TASK_HEARTBEAT, TASK_COMPLETED, TASK_FAILED) backed by computational checkpointing of Swarm state and Scratchpad data for crash rollback.',
    components: ['Lifecycle Emitter', 'Swarm Checkpointer', 'Scratchpad Snapshots', 'backward-cpp Crash Handler'],
    constraints: ['Emit TASK_HEARTBEAT on long Proot/Swarm steps', 'Support CANCEL_TASK interruption via requestId', 'Restore last checkpoint after SIGSEGV/OOM'],
    targetSection: 'uds-harness',
  },
  {
    id: 'directives',
    index: '10',
    title: 'The Directive Engine (Rule List)',
    layer: 'Cognition & Swarm',
    summary:
      'Uses the inja template engine to inject active presets, custom directives, and task rules into the system prompt, guarded by the 3-attempt Loop Breaker.',
    components: ['inja Template Compiler', 'Active Directive Injector', '3-Attempt Loop Breaker', 'Gotcha Re-evaluation Hook'],
    constraints: ['Halt repeated failure loops at loopBreakerMaxAttempts (default 3)', 'Cross-check Gotcha List before retry', 'Report loop-breaker abort via TASK_FAILED'],
    targetSection: 'uds-harness',
  },
];

export const LOCKED_LIBRARIES: LockedLibrary[] = [
  { name: 'nlohmann/json', acquisition: 'Build-Time', role: 'NDJSON UDS framing & schema serialization', subsystem: '06 · API & UDS', license: 'MIT' },
  { name: 'ExprTK', acquisition: 'Build-Time', role: 'Sub-millisecond algebraic & physics expression parser', subsystem: '04 · Maths Engine', license: 'MIT' },
  { name: 'dr_wav', acquisition: 'Build-Time', role: 'Zero-dependency WAV PCM audio I/O for TTS/STT', subsystem: '05 · Audio & Soul', license: 'MIT-0' },
  { name: 'spdlog', acquisition: 'Build-Time', role: 'Structured ring-buffer black-box diagnostics', subsystem: '09 · Black Box', license: 'MIT' },
  { name: 'fmt', acquisition: 'Build-Time', role: 'Fast type-safe string formatting', subsystem: '01 · Core Runtime', license: 'MIT' },
  { name: 'mimalloc', acquisition: 'Build-Time', role: 'Low-fragmentation allocator for tensor & KV buffers', subsystem: '01 · Inference', license: 'MIT' },
  { name: 'GLM', acquisition: 'Build-Time', role: 'Vectors, matrices, quaternions for physics/3D math', subsystem: '04 · Maths Engine', license: 'MIT' },
  { name: 'miniz', acquisition: 'Build-Time', role: 'In-memory deflate/zip for checkpoint snapshots', subsystem: '09 · Checkpointing', license: 'MIT' },
  { name: 'tinygltf', acquisition: 'Build-Time', role: '3D scene geometry inspection & spatial payloads', subsystem: '04 · Maths Engine', license: 'MIT' },
  { name: 'valijson', acquisition: 'Build-Time', role: 'JSON Schema validation for UDS & ctx.tab contracts', subsystem: '03 · Plugins / UDS', license: 'BSD-2' },
  { name: 'backward-cpp', acquisition: 'Build-Time', role: 'Stack trace capture for Black Box crash recovery', subsystem: '09 · Black Box', license: 'MIT' },
  { name: 'inja', acquisition: 'Build-Time', role: 'Dynamic system prompt & directive template engine', subsystem: '10 · Directives', license: 'MIT' },
  { name: 'stb_image', acquisition: 'Build-Time', role: 'Single-header PNG/JPEG decoder for mmproj screenshots & vision', subsystem: '01 · Vision / mtmd', license: 'MIT / Public Domain' },

  { name: 'llama.cpp', acquisition: 'Setup Wizard', role: 'GGUF CPU/NEON inference, speculative decoding & disk KV cache', subsystem: '01 · Inference', license: 'MIT' },
  { name: 'libmtmd', acquisition: 'Setup Wizard', role: 'Multimodal mmproj image & screen-capture token encoding', subsystem: '01 · Vision / mtmd', license: 'MIT' },
  { name: 'Vulkan / OpenCL (ggml)', acquisition: 'Setup Wizard', role: 'Adreno / Mali GPU backend offload when thermal headroom allows', subsystem: '01 · GPU Offload', license: 'Apache-2.0 / MIT' },
  { name: 'whisper.cpp', acquisition: 'Setup Wizard', role: 'ARM64 NEON offline speech-to-text & prosody cadence metrics', subsystem: '05 · Audio & Soul', license: 'MIT' },
  { name: 'sherpa-onnx (Kokoro + Silero VAD)', acquisition: 'Setup Wizard', role: 'On-device kokoro-en-v0_19 streaming TTS & Silero VAD barge-in', subsystem: '05 · Audio & Soul', license: 'Apache-2.0' },
  { name: 'sqlite-vec (+ FTS5)', acquisition: 'Setup Wizard', role: 'Hybrid BM25 full-text + vector similarity recall in SQLite', subsystem: '02 · Memory & RAG', license: 'MIT / Apache-2.0' },
  { name: 'tree-sitter', acquisition: 'Setup Wizard', role: 'AST symbol-boundary chunking across active project workspaces', subsystem: '02 · Workspace RAG', license: 'MIT' },
  { name: 'OpenSSL', acquisition: 'Setup Wizard', role: 'TLS verification with Android/Mozilla cacert.pem for Cloud SSE', subsystem: '06 · Online API', license: 'Apache-2.0' },
  { name: 'libsodium', acquisition: 'Setup Wizard', role: 'Key handling & cryptographic verification', subsystem: '06 · Vault & API', license: 'ISC' },
  { name: 'Eigen', acquisition: 'Setup Wizard', role: 'Dense/sparse linear algebra & cosine RAG math', subsystem: '02 · RAG / Maths', license: 'MPL-2.0' },
  { name: 'cpr', acquisition: 'Setup Wizard', role: 'C++ HTTP/SSE streaming client for Gemini/OpenAI/Anthropic/OpenRouter', subsystem: '06 · API Router', license: 'MIT' },
  { name: 're2', acquisition: 'Setup Wizard', role: 'Linear-time regex for Gotcha signature matching', subsystem: '02 · Gotcha List', license: 'BSD-3' },
  { name: 'zstd', acquisition: 'Setup Wizard', role: 'High-ratio compression for Hippocampus & checkpoints', subsystem: '02 · Memory', license: 'BSD-3' },
  { name: 'libzip', acquisition: 'Setup Wizard', role: 'Archive extraction for model packs & plugin bundles', subsystem: '03 · Plugins', license: 'BSD-3' },
  { name: 'Oboe', acquisition: 'Setup Wizard', role: 'Low-latency Android AAudio/OpenSL playback & capture', subsystem: '05 · Audio & Soul', license: 'Apache-2.0' },
  { name: 'Rubber Band', acquisition: 'Setup Wizard', role: 'Real-time pitch & tempo shifting for kokoro-82m', subsystem: '05 · Streaming TTS', license: 'GPL/Commercial' },
  { name: 'libseccomp', acquisition: 'Setup Wizard', role: 'Syscall sandboxing for ARM64 .so Lua extensions', subsystem: '08 · Sandbox QA', license: 'LGPL-2.1' },
  { name: 'libgit2', acquisition: 'Setup Wizard', role: 'Repository inspection & workspace diff tracking', subsystem: '03 · Tooling', license: 'GPLv2 w/ linking' },
  { name: 'libuv', acquisition: 'Setup Wizard', role: 'Asynchronous event loop for UDS & Proot pipes', subsystem: '06 · UDS Server', license: 'MIT' },
  { name: 'LMDB', acquisition: 'Setup Wizard', role: 'Memory-mapped B+tree KV store for Soul & Gotchas', subsystem: '02 · Memory', license: 'OpenLDAP' },
];

export const INITIAL_GOTCHAS: GotchaEntry[] = [
  {
    id: 1,
    title: 'Android Abstract UDS Permission Denied on Restricted SELinux Context',
    errorSignature: 'connect(@lilith_brain_uds): EACCES',
    rootCause: 'Isolated service UID lacks abstract unix_stream_socket policy under strict OEM SELinux.',
    mitigationRule: 'Automatically bind and probe <app_files_dir>/lilith_brain.sock filesystem fallback with 0600 permissions.',
    severity: 'HIGH',
    hits: 4,
  },
  {
    id: 2,
    title: 'Node/Rust Toolchain Bleed into Core APK',
    errorSignature: 'CMake Error: Cargo or npm invoked during NDK abiFilters arm64-v8a build',
    rootCause: 'External repositories morluto/rea and storytold/craft-anything attempted native APK bundling.',
    mitigationRule: 'Keep REA and Craft Anything strictly inside Proot Kali Linux; invoke via LuaJIT CLI wrapper plugins only.',
    severity: 'CRITICAL',
    hits: 2,
  },
  {
    id: 3,
    title: 'Big Core Thermal Throttling Spike During Speculative Verification',
    errorSignature: 'thermal_zone0 > 78000 mC; tok/s drop > 45%',
    rootCause: 'Sustained 3B verifier pinning on Cortex-X big cores caused DVFS thermal clamp.',
    mitigationRule: 'When thermalThrottled=true, migrate background RAG/Hippocampus to LITTLE cores and lower draft lookahead to 2 tokens.',
    severity: 'MEDIUM',
    hits: 7,
  },
  {
    id: 4,
    title: 'Cordis Fiber Deadlock on Hot-Reload Without Dependency Unbind',
    errorSignature: 'lua_pcall: ctx.fiber re-entrant yield across stale upvalue',
    rootCause: 'Plugin fiber retained reference to unloaded ARM64 .so symbol after hot-swap.',
    mitigationRule: 'Dispose reactive dependency graph in ctx:dispose() before dlclose() and fiber re-entry.',
    severity: 'HIGH',
    hits: 3,
  },
];

export const INITIAL_RAG_SNIPPETS: RagSnippet[] = [
  {
    id: 'rag-01',
    domain: 'Core Engine',
    source: 'uds_contract_v1.md',
    score: 0.94,
    text: 'Primary transport uses newline-delimited UTF-8 JSON over SOCK_STREAM checking @lilith_brain_uds then <app_files_dir>/lilith_brain.sock.',
  },
  {
    id: 'rag-02',
    domain: 'Game Physics',
    source: 'grimoire_kinematics.mmap',
    score: 0.89,
    text: 'Semi-implicit Euler integration updates velocity v_{n+1} = v_n + a_n * dt prior to position x_{n+1} = x_n + v_{n+1} * dt for symplectic energy stability.',
  },
  {
    id: 'rag-03',
    domain: 'Astrophysics',
    source: 'grimoire_orbital.mmap',
    score: 0.86,
    text: 'Vis-viva equation v^2 = GM * (2/r - 1/a) relates instantaneous orbital speed v to radial distance r and semi-major axis a.',
  },
  {
    id: 'rag-04',
    domain: 'Security QA',
    source: 'proot_kali_audit.md',
    score: 0.91,
    text: 'Run Semgrep and clang-tidy asynchronously before gdb symbol inspection; isolate Nmap/SQLmap invocations inside Proot Kali namespace.',
  },
  {
    id: 'rag-05',
    domain: 'Calculus',
    source: 'grimoire_sympy.mmap',
    score: 0.84,
    text: 'Route closed-form symbolic integrals and Jacobian derivations to Proot Python SymPy while keeping scalar telemetry checks in ExprTK.',
  },
  {
    id: 'rag-06',
    domain: 'Blender & Godot CLI',
    source: 'godot_blender_rag.jsonl',
    score: 0.92,
    text: 'Godot 4 headless CLI: godot --headless --path <dir> [--check-only] [--doctool xml_dir] [--export-pack Android out.pck]. Load GLB/VRM with GLTFDocument + Skeleton3D.set_bone_pose_rotation().',
  },
  {
    id: 'rag-07',
    domain: 'Blender & Godot CLI',
    source: 'godot_blender_rag.jsonl',
    score: 0.90,
    text: 'Blender headless CLI: blender --background --python blender_avatar_rig.py -- <in.vrm|glb|zip> <out.glb> unpacks ZIP, normalizes game bones to VRM Humanoid, or runs ARMATURE_AUTO heat weights.',
  },
];

export const INITIAL_SCRATCHPAD = `[Blackboard · Swarm Shared State]
- Active Target: Reverse-engineer ARM64 ELF header & verify UDS NDJSON framing
- Checkpointed Step: 2/4 (Hippocampus summary committed to SQLite)
- Pending Tool: rea_wrapper.lua (Proot Kali sandbox)
- Vault Status: Blind lookup ready for GITHUB_PAT`;
