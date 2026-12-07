import { GotchaEntry, LockedLibrary, RagSnippet, SubsystemSpec } from '../types/lilith';

export const SUBSYSTEMS: SubsystemSpec[] = [
  {
    id: 'inference',
    index: '01',
    title: 'Core Inference & Speed',
    layer: 'Core Runtime',
    summary:
      'C++20 llama.cpp core (safe baseline armv8.2-a+dotprod+fp16 with opt-in i8mm) featuring zero-copy mmap GGUF, n_ctx overflow compaction guard, RAM & draft LCP KV reuse, batched K=4 speculative decoding, persistent TLS keep-alive SSE, GBNF JSON grammar, full libmtmd offline + online base64 vision, and Vulkan/OpenCL offload.',
    components: [
      'n_ctx Overflow Compaction Guard',
      'libmtmd + Online Base64 Vision',
      'RAM & Draft LCP KV Reuse',
      'Batched K=4 Speculative Decoder',
      'Safe ARMv8.2 Baseline (i8mm Opt-In)',
    ],
    constraints: ['Compact older short_history & ragSnippets before hitting n_ctx limit', 'Inject stb_image/mmproj & base64 inlineData/image_url vision payloads', 'Default LILITH_ARM_I8MM OFF to avoid SIGILL on mid-tier ARM64 SoCs'],
    targetSection: 'scaffold',
  },
  {
    id: 'memory',
    index: '02',
    title: 'Memory, Knowledge & Self-Improvement',
    layer: 'Memory & Knowledge',
    summary:
      'Three-tier Biological Memory anchored to unified <app_files_dir> paths: persistent ShortTermMemoryBuffer with zero-cloud-cost Rolling Auto-Compactor (>10 turns / >3,200 chars / >70% n_ctx / manual /compact) summarizing aged turns into Hippocampus zstd + Long-Term SQLite + short_term_sessions survival across restarts, self-healing sleep consolidation, and SQLite-cached Tree-sitter AST Workspace RAG.',
    components: ['Unified <app_files_dir> Paths', 'Rolling Auto-Compactor ($0)', 'SQLite FTS5 + 384-d RRF Hybrid', 'Self-Healing Sleep Consolidator', 'SQLite-Cached AST Workspace RAG'],
    constraints: ['Summarize aged turns offline before RAM/n_ctx eviction into Hippocampus + Long-Term SQLite', 'Persist short_term_sessions + rolling summary cleanly on SIGTERM/shutdown', 'Cache Tree-sitter/brace AST chunks per mtime_ns in workspace_ast_chunks'],
    targetSection: 'memory',
  },
  {
    id: 'plugins',
    index: '03',
    title: 'Plugin & Tool Ecosystem (REA & Craft)',
    layer: 'Plugins & Sandbox',
    summary:
      'Cordis-inspired LuaJIT VM with GotchaInterceptor + LoopBreaker auto-retry (run_lua_with_gotcha_retry) across all 7 Proot/Lua tools, 4-step Agentic ReAct [TOOL:...] loop (maths, convert, workspace_read, blender_skill, apk_build), lazy 28-skill EL4CTEO Blender runner, Offline APK Builder, and Proot Kali wrappers.',
    components: ['Gotcha Auto-Retry Wrapper', '4-Step Agentic ReAct Tool Loop', 'Lazy 28-Skill Blender Runner', 'Offline APK Builder', 'Universal File Converter'],
    constraints: ['Intercept Blender/Godot/APK/Proot failures via RE2 Gotcha rules & auto-retry', 'Validate agentic workspace_read & convert paths against workspace_root', 'Hydrate only 1-2 matched SKILL.md files lazily per turn'],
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
      'mmap Soul Matrix under <app_files_dir>/soul_lmdb with emotional decay, user mood mirroring, unrestricted Avatar banter, whisper.cpp STT + prosody, full-duplex VOICE_BARGE_IN cancellation, and async VoiceClauseStreamer synthesizing 16-bit PCM WAV via KokoroTtsStreamer into TTS_AUDIO_FRAME packets.',
    components: ['mmap Soul Matrix (40 Emotions)', 'Async VoiceClauseStreamer -> WAV', 'Full-Duplex VOICE_BARGE_IN', 'TTS_AUDIO_FRAME Emitter', 'Rubber Band Pitch/Tempo'],
    constraints: ['Stream synthesized PCM WAV frames via TTS_AUDIO_FRAME without blocking decode', 'Halt active Kokoro synthesis immediately on VOICE_BARGE_IN', 'Unlock all 40 Soul traits exclusively in avatar_chat'],
    targetSection: 'labs',
  },
  {
    id: 'api-uds',
    index: '06',
    title: 'API & Network Management',
    layer: 'Core Runtime',
    summary:
      'SOCK_STREAM NDJSON UDS server (supporting VOICE_BARGE_IN, TTS_AUDIO_FRAME, CANCEL_TASK, LIST_SKILLS) paired with OpenSSL Cloud SSE Router (Gemini, OpenAI, Anthropic, Groq, OpenRouter, DeepSeek) featuring prefix-cache-safe payloads (Anthropic cache_control: ephemeral, invariant system prefix, cached-token reporting), multimodal image payloads, Android CA certs, Blind Vault keys, and offline Failover.',
    components: ['NDJSON UDS Server', 'Prompt-Cache Cloud SSE Router', 'OpenSSL Android CA Bundle', 'Blind Vault Client', 'Offline Failover Guard'],
    constraints: ['Never persist Vault secrets to SQLite/LMDB', 'Attach cache_control: ephemeral & keep static system prefix invariant', 'Fallback seamlessly to local Dolphin 3B on Failover/Hybrid'],
    targetSection: 'uds-harness',
  },
  {
    id: 'swarm',
    index: '07',
    title: 'Swarm Mode',
    layer: 'Cognition & Swarm',
    summary:
      'True Multi-Pass execution topologies: Relay Swarm (Architect -> Critic -> Refiner offline sequential passes), Parallel Swarm (concurrent std::async cloud passes + local/cloud synthesis), Hybrid Swarm (cloud research + local offline synthesis), and Failover Swarm, with miniz compressed disk checkpoints.',
    components: ['Multi-Pass Relay Swarm', 'Concurrent Parallel Swarm', 'Hybrid Cloud->Local Orchestrator', 'Failover Router'],
    constraints: ['Persist compressed miniz SwarmCheckpoints after every worker pass', 'Execute concurrent cloud workers via std::async in Parallel mode', 'Share inter-agent state cleanly via Scratchpad blackboard'],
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
      'Deterministic NDJSON event stream backed by SwarmCheckpointer (miniz mz_compress2 deflate to <app_files_dir>/checkpoints/<reqId>.ckpt.z) for crash rollback, cancel propagation, and backward-cpp recovery.',
    components: ['Lifecycle Emitter', 'miniz SwarmCheckpointer', 'Scratchpad Snapshots', 'backward-cpp Crash Handler'],
    constraints: ['Persist zlib-compressed JSON checkpoints across Relay/Parallel stages', 'Support CANCEL_TASK & VOICE_BARGE_IN interruption via requestId', 'Restore last checkpoint after SIGSEGV/OOM'],
    targetSection: 'uds-harness',
  },
  {
    id: 'directives',
    index: '10',
    title: 'The Directive Engine (Rule List)',
    layer: 'Cognition & Swarm',
    summary:
      'Uses the inja template engine to split static invariant instructions (cached system prefix) from volatile per-turn context (<turn_context> user prefix: Soul, mood, lazy skills, RAG, summary, scratchpad) so Gemini, Anthropic, DeepSeek, OpenAI, and llama.cpp reuse prefix KV/prompt caches, guarded by LoopBreaker + RE2 GotchaInterceptor auto-retry.',
    components: ['Static/Dynamic Prompt Splitter', 'inja Template Compiler', '3-Attempt Loop Breaker', 'RE2 Gotcha Auto-Retry'],
    constraints: ['Keep static system prompt byte-identical across turns for 75-90% prefix cache hits', 'Isolate changing Soul/RAG/summary state into <turn_context> on active user turn', 'Halt repeated failure loops at loopBreakerMaxAttempts (default 3)'],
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
