import React, { useEffect, useRef, useState } from 'react';
import {
  DynamicTabSchema,
  GotchaEntry,
  HarnessTab,
  InboundMessage,
  InferMode,
  InferRequestPayload,
  OutboundMessage,
  RagSnippet,
  ReasoningMode,
  SwarmMode,
  UdsPacketLog,
} from '../types/lilith';
import {
  blendTopEmotions,
  detectUserMoodAndShift,
  PERSONALITY_PRESETS,
  WIT_MODES,
} from '../data/soulSpectrumData';
import { serializePacket, validateNdjsonPacket } from '../utils/udsSimulator';
import { DynamicTabRenderer } from './DynamicTabRenderer';
import { Play, Square, Send, KeyRound, Trash2, Radio, MousePointerClick } from 'lucide-react';

interface UdsHarnessPanelProps {
  gotchas: GotchaEntry[];
  ragSnippets: RagSnippet[];
  scratchpad: string;
  onUpdateScratchpad: (text: string) => void;
  onRecordGotcha: (entry: Omit<GotchaEntry, 'id' | 'hits'>) => void;
}

type PresetId =
  | 'standard'
  | 'online-failover'
  | 'avatar-tts'
  | 'image-gen'
  | 'blender-rig'
  | 'godot-cli'
  | 'rea'
  | 'craft-vault'
  | 'loop-breaker'
  | 'screen-web'
  | 'proot-shell'
  | 'compact-mem'
  | 'active-project';

const LOCAL_MODEL_OPTIONS = [
  'Dolphin3.0-Qwen2.5-3b-Q4_K_M.gguf',
  'qwen2.5-0.5b-Q8_0.gguf',
  'Qwen3.5-4B-Uncensored-HauhauCS-Aggressive-Q4_K_M.gguf',
  'Gemma-4-E4B-Uncensored-HauhauCS-Aggressive-Q4_K_M.gguf',
  'Qwen2.5-Coder-7B-Instruct-Q4_K_M.gguf',
  'Qwen3.5-9B-Uncensored-HauhauCS-Aggressive-Q4_K_M.gguf',
  'dolphin-2.6-mistral-7b.Q4_K_M.gguf',
  'stable-diffusion-v1-5-pruned-emaonly-Q4_0.gguf',
  'anything-v5.q4_1.gguf',
  'gemini-2.5-flash',
  'gemini-2.5-pro',
  'gpt-4o',
  'claude-sonnet-4-5',
  'openrouter:deepseek-r1',
];

export const UdsHarnessPanel: React.FC<UdsHarnessPanelProps> = ({
  gotchas,
  ragSnippets,
  scratchpad,
  onUpdateScratchpad,
  onRecordGotcha,
}) => {
  const [endpoint, setEndpoint] = useState<'abstract' | 'filesystem'>('abstract');
  const [prompt, setPrompt] = useState(
    'Analyze ARM64 ELF symbol table and optimize KV cache pinning under thermal load.'
  );
  const [mode, setMode] = useState<InferMode>('Standard');
  const [reasoningMode, setReasoningMode] = useState<ReasoningMode>('Deep Think');
  const [swarmMode, setSwarmMode] = useState<SwarmMode>('Hybrid');
  const [harnessTab, setHarnessTab] = useState<HarnessTab>('agent_chat');
  const [soulPreset, setSoulPreset] = useState<string>('unfiltered-bestie');
  const [witMode, setWitMode] = useState<string>('Blunt Profanity');
  const [voiceGender, setVoiceGender] = useState<string>('female');
  const [modelId, setModelId] = useState('Dolphin3.0-Qwen2.5-3b-Q4_K_M.gguf');
  const [activeProjectName, setActiveProjectName] = useState('lilith-avatar-stage');
  const [workspaceRoot, setWorkspaceRoot] = useState('/storage/emulated/0/LilithProjects/lilith-avatar-stage');
  const [activeBotName, setActiveBotName] = useState('Lilith-Architect');
  const [activeBotPrompt, setActiveBotPrompt] = useState(
    'Operate with big.LITTLE core awareness, strict Gotcha guards, and concise technical accuracy.'
  );
  const [directivesText, setDirectivesText] = useState(
    'Inject inja rule presets\nHalt at 3 identical tool failures\nKeep REA & Craft Anything scoped to workspaceRoot'
  );
  const [soulBanterEnabled, setSoulBanterEnabled] = useState(false);
  const [lilithNsfw, setLilithNsfw] = useState(false);
  const [thermalThrottled, setThermalThrottled] = useState(false);
  const [allowDeviceActions, setAllowDeviceActions] = useState(false);
  const [loopBreakerMaxAttempts, setLoopBreakerMaxAttempts] = useState(3);

  const [isRunning, setIsRunning] = useState(false);
  const [activeRequestId, setActiveRequestId] = useState<string | null>(null);
  const [lifecycleState, setLifecycleState] = useState<string>('Idle');
  const [streamedOutput, setStreamedOutput] = useState<string>('');
  const [packetLogs, setPacketLogs] = useState<UdsPacketLog[]>([]);
  const [logFilter, setLogFilter] = useState<'all' | 'outbound' | 'inbound'>('all');
  const [pendingVaultAlias, setPendingVaultAlias] = useState<string | null>(null);
  const [pendingAction, setPendingAction] = useState<Extract<InboundMessage, { type: 'ACTION_REQUEST' }> | null>(null);
  const [vaultSecretInput, setVaultSecretInput] = useState('ghp_lilith_demo_ephemeral_token');
  const [dynamicTab, setDynamicTab] = useState<DynamicTabSchema | null>(null);
  const [harnessBuildingSignal, setHarnessBuildingSignal] = useState(false);
  const [customJsonDraft, setCustomJsonDraft] = useState('{"type":"PING"}');

  const timersRef = useRef<number[]>([]);
  const vaultResolveRef = useRef<((found: boolean, secret: string) => void) | null>(null);
  const actionResolveRef = useRef<((approved: boolean) => void) | null>(null);

  const clearTimers = () => {
    timersRef.current.forEach((id) => window.clearTimeout(id));
    timersRef.current = [];
  };

  useEffect(() => {
    return () => clearTimers();
  }, []);

  const appendPacket = (direction: 'outbound' | 'inbound', msg: OutboundMessage | InboundMessage | string) => {
    const rawJson = typeof msg === 'string' ? msg : serializePacket(msg);
    const validation = validateNdjsonPacket(rawJson, direction);
    let messageType = 'UNKNOWN';
    try {
      const parsed = JSON.parse(rawJson) as { type?: string };
      if (parsed.type) messageType = parsed.type;
    } catch {
      messageType = 'INVALID_JSON';
    }
    const now = new Date();
    const timestamp = now.toTimeString().slice(0, 8);
    setPacketLogs((prev) => [
      {
        id: `${Date.now()}-${Math.random().toString(36).slice(2, 7)}`,
        timestamp,
        direction,
        messageType,
        rawJson,
        valid: validation.valid,
        validationNote: validation.note,
      },
      ...prev,
    ]);
  };

  const emitInbound = (msg: InboundMessage) => {
    appendPacket('inbound', msg);
    if (msg.type === 'TASK_STARTED') {
      setLifecycleState(`Running · ${msg.detail}`);
    } else if (msg.type === 'TASK_HEARTBEAT') {
      setLifecycleState(`Heartbeat · ${msg.detail}`);
    } else if (msg.type === 'TOKEN_DELTA') {
      setStreamedOutput((prev) => prev + msg.delta);
    } else if (msg.type === 'VAULT_SECRET_REQUEST') {
      setPendingVaultAlias(msg.alias);
      setLifecycleState(`Waiting for Blind Vault · ${msg.alias}`);
    } else if (msg.type === 'ACTION_REQUEST') {
      setPendingAction(msg);
      setLifecycleState(`Waiting for User Action Consent · ${msg.actionType}`);
    } else if (msg.type === 'DYNAMIC_TAB_SCHEMA') {
      try {
        const parsed = JSON.parse(msg.schemaJson) as DynamicTabSchema;
        setDynamicTab(parsed);
      } catch {
        // ignore invalid preview schema
      }
    } else if (msg.type === 'IMAGE_GENERATED') {
      setLifecycleState(`Image Rendered · ${msg.width}x${msg.height} · ${msg.imagePath}`);
    } else if (msg.type === 'SCRATCHPAD_UPDATE') {
      onUpdateScratchpad(msg.text);
    } else if (msg.type === 'GOTCHA_RECORD') {
      onRecordGotcha({
        title: msg.title,
        errorSignature: msg.errorSignature,
        rootCause: msg.rootCause,
        mitigationRule: msg.mitigationRule,
        severity: msg.severity,
      });
    } else if (msg.type === 'WORKSPACE_WRITE') {
      setLifecycleState(`Workspace Write · ${msg.path}`);
    } else if (msg.type === 'WORKSPACE_REFRESH') {
      setLifecycleState(`Workspace Refreshed · ${workspaceRoot || 'active project'}`);
    } else if (msg.type === 'TASK_COMPLETED') {
      setLifecycleState(`Completed · ${msg.detail}`);
      setIsRunning(false);
    } else if (msg.type === 'TASK_FAILED') {
      setLifecycleState(`Failed · ${msg.error}`);
      setIsRunning(false);
    }
  };

  const applyPreset = (preset: PresetId) => {
    if (preset === 'standard') {
      setHarnessTab('agent_chat');
      setMode('Standard');
      setReasoningMode('Fast');
      setSwarmMode('Relay');
      setModelId('Dolphin3.0-Qwen2.5-3b-Q4_K_M.gguf');
      setThermalThrottled(false);
      setSoulBanterEnabled(false);
      setAllowDeviceActions(false);
      setPrompt('Benchmark 0.5B draft + 3B verifier speculative decoding with mmap KV prefix reuse.');
    } else if (preset === 'avatar-tts') {
      setHarnessTab('avatar_chat');
      setMode('Standard');
      setReasoningMode('Fast');
      setSwarmMode('Relay');
      setSoulPreset('unfiltered-bestie');
      setWitMode('Blunt Profanity');
      setModelId('Qwen3.5-4B-Uncensored-HauhauCS-Aggressive-Q4_K_M.gguf');
      setThermalThrottled(false);
      setSoulBanterEnabled(true);
      setAllowDeviceActions(false);
      setActiveBotName('Lilith-Avatar');
      setActiveBotPrompt('Unfiltered personal voice companion: react naturally to my mood with zero corporate stiffness.');
      setPrompt('Haha rough fucking shift today, honestly pissed at how broken everything was—hit me with a dark joke.');
    } else if (preset === 'image-gen') {
      setHarnessTab('agent_chat');
      setMode('Standard');
      setReasoningMode('Fast');
      setSwarmMode('Relay');
      setModelId('anything-v5.q4_1.gguf');
      setThermalThrottled(false);
      setSoulBanterEnabled(false);
      setAllowDeviceActions(false);
      setPrompt('Generate image: cyberpunk neon Tokyo alley in rain, cinematic volumetric lighting');
    } else if (preset === 'blender-rig') {
      setHarnessTab('projects');
      setMode('Standard');
      setReasoningMode('Agentic');
      setSwarmMode('Relay');
      setModelId('Qwen2.5-Coder-7B-Instruct-Q4_K_M.gguf');
      setThermalThrottled(false);
      setAllowDeviceActions(false);
      setPrompt('Inspect and auto-rig /storage/emulated/0/Download/vrm models/crimson_empress.glb in headless Blender for AI Avatar tab.');
    } else if (preset === 'godot-cli') {
      setHarnessTab('coding');
      setMode('Standard');
      setReasoningMode('Agentic');
      setSwarmMode('Relay');
      setModelId('Qwen2.5-Coder-7B-Instruct-Q4_K_M.gguf');
      setThermalThrottled(false);
      setAllowDeviceActions(false);
      setPrompt('Run Godot CLI --check-only on /workspace/godot_avatar_stage and refresh --doctool RAG docs.');
    } else if (preset === 'screen-web') {
      setHarnessTab('agent_chat');
      setMode('Standard');
      setReasoningMode('Agentic');
      setSwarmMode('Relay');
      setModelId('Qwen3.5-4B-Uncensored-HauhauCS-Aggressive-Q4_K_M.gguf');
      setAllowDeviceActions(true);
      setPrompt('Check https://example.com and tap the "More information" button on my phone screen.');
    } else if (preset === 'rea') {
      setHarnessTab('coding');
      setMode('REA');
      setReasoningMode('Agentic');
      setSwarmMode('Hybrid');
      setModelId('Qwen2.5-Coder-7B-Instruct-Q4_K_M.gguf');
      setPrompt('Run morluto/rea inside Proot Kali Linux on /workspace/samples/libtarget.so and inspect JNI exports.');
    } else if (preset === 'craft-vault') {
      setHarnessTab('build');
      setMode('Craft');
      setReasoningMode('Deep Think');
      setSwarmMode('Parallel');
      setPrompt('Fetch private synthesis manifest using GITHUB_PAT and execute Craft Anything linux-aarch64 CLI.');
    } else if (preset === 'loop-breaker') {
      setHarnessTab('coding');
      setMode('REA');
      setReasoningMode('Agentic');
      setSwarmMode('Failover');
      setLoopBreakerMaxAttempts(3);
      setPrompt('Trigger Loop Breaker test: retry failing Proot binary invocation until 3-attempt rule captures Gotcha.');
    } else if (preset === 'online-failover') {
      setHarnessTab('agent_chat');
      setMode('Standard');
      setReasoningMode('Deep Think');
      setSwarmMode('Failover');
      setModelId('gemini-2.5-flash');
      setThermalThrottled(false);
      setSoulBanterEnabled(false);
      setAllowDeviceActions(false);
      setActiveBotName('Lilith-CloudRouter');
      setPrompt('Compare ARM64 Vulkan ggml offload latencies and fall back to offline GGUF if cloud API key is unavailable.');
    } else if (preset === 'proot-shell') {
      setHarnessTab('coding');
      setMode('Standard');
      setReasoningMode('Fast');
      setSwarmMode('Relay');
      setModelId('proot-shell');
      setThermalThrottled(false);
      setSoulBanterEnabled(false);
      setLilithNsfw(false);
      setAllowDeviceActions(false);
      setPrompt('/proot [netBlocked=true] uname -a && ls -la');
    } else if (preset === 'compact-mem') {
      setHarnessTab('agent_chat');
      setMode('Standard');
      setReasoningMode('Fast');
      setSwarmMode('Relay');
      setModelId('gemini-2.5-flash');
      setThermalThrottled(false);
      setSoulBanterEnabled(false);
      setLilithNsfw(false);
      setAllowDeviceActions(false);
      setPrompt('/compact');
    } else if (preset === 'active-project') {
      setHarnessTab('projects');
      setMode('Craft');
      setReasoningMode('Agentic');
      setSwarmMode('Relay');
      setActiveProjectName('lilith-cpp-math');
      setWorkspaceRoot('/storage/emulated/0/LilithProjects/lilith-cpp-math');
      setModelId('Qwen2.5-Coder-7B-Instruct-Q4_K_M.gguf');
      setAllowDeviceActions(false);
      setPrompt('Scaffold src/solver.cpp inside the active project workspaceRoot and trigger Harness WORKSPACE_WRITE.');
    }
  };

  const buildInferPayload = (reqId: string): InferRequestPayload => ({
    type: 'INFER_REQUEST',
    requestId: reqId,
    prompt,
    mode,
    reasoningMode,
    modelId,
    swarmMode,
    harnessTab,
    soulPreset: harnessTab === 'avatar_chat' || lilithNsfw ? soulPreset : undefined,
    witMode: harnessTab === 'avatar_chat' || lilithNsfw ? witMode : undefined,
    activeProjectName: activeProjectName.trim() || undefined,
    workspaceRoot: workspaceRoot.trim() || undefined,
    soulBanterEnabled: harnessTab === 'avatar_chat' || lilithNsfw ? true : soulBanterEnabled,
    lilithNsfw,
    unrestrictedMode: lilithNsfw || harnessTab === 'avatar_chat',
    thermalThrottled,
    allowDeviceActions,
    loopBreakerMaxAttempts,
    voiceGender,
    activeBotName,
    activeBotPrompt,
    activeDirectives: directivesText
      .split('\n')
      .map((s) => s.trim())
      .filter(Boolean),
    activeSkills: [
      { name: 'rea-reverse-engineer', triggerCommand: 'rea.analyze', category: 'Proot CLI' },
      { name: 'craft-anything-cli', triggerCommand: 'craft.run', category: 'Proot CLI' },
    ],
    ragSnippets: ragSnippets.slice(0, 3).map((r) => `[${r.domain}] ${r.text}`),
    gotchas: gotchas.map((g) => ({
      id: g.id,
      title: g.title,
      errorSignature: g.errorSignature,
      mitigationRule: g.mitigationRule,
    })),
    attachments: [
      {
        displayName: 'libtarget.so',
        isImage: false,
        sizeBytes: 184320,
        textSnippet: 'ELF 64-bit LSB shared object, ARM aarch64, version 1 (SYSV)',
      },
    ],
    scratchpad,
  });

  const handlePing = () => {
    appendPacket('outbound', { type: 'PING' });
    const t = window.setTimeout(() => {
      emitInbound({ type: 'PONG', engine: 'lilith-cpp-brain', version: '1.0' });
    }, 120);
    timersRef.current.push(t);
  };

  const handleToggleHarnessActivity = () => {
    const next = !harnessBuildingSignal;
    setHarnessBuildingSignal(next);
    appendPacket('outbound', {
      type: 'HARNESS_ACTIVITY',
      building: next,
      taskLabel: next ? 'Gradle / CMake build' : 'Idle',
      charging: false,
    });
    setLifecycleState(
      next
        ? 'Harness Building · Sleep Consolidation paused (LMK Guard)'
        : 'Harness Idle · Sleep Consolidation permitted on LITTLE cores'
    );
  };

  const handleVoicePrewarm = () => {
    appendPacket('outbound', {
      type: 'VOICE_PREWARM',
      botName: activeBotName,
      modelId,
      thermalThrottled,
    });
    const t = window.setTimeout(() => {
      emitInbound({
        type: 'TASK_HEARTBEAT',
        detail: `Pre-warmed Big cores 4-7 + resident 0.5B/3B KV + LMDB/SQLite WAL for ${activeBotName}`,
      });
    }, 80);
    timersRef.current.push(t);
  };

  const handleRunInference = () => {
    clearTimers();
    const reqId = `req-${Date.now().toString(36)}`;
    setActiveRequestId(reqId);
    setIsRunning(true);
    setStreamedOutput('');
    setPendingVaultAlias(null);
    setPendingAction(null);
    const payload = buildInferPayload(reqId);
    appendPacket('outbound', payload);

    const schedule = (ms: number, fn: () => void) => {
      const id = window.setTimeout(fn, ms);
      timersRef.current.push(id);
    };

    const coreInfo = thermalThrottled
      ? 'Thermal Override active: migrated to LITTLE cores 0-3'
      : 'Pinned inference to Big cores 4-7 (mmap zero-copy)';

    schedule(100, () => {
      emitInbound({
        type: 'TASK_STARTED',
        detail: `${reqId} · ${mode}/${reasoningMode}/${swarmMode} · ${coreInfo}`,
      });
    });

    if (modelId === 'proot-shell') {
      const netBlocked = prompt.includes('[netBlocked=true]');
      schedule(180, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `proot-shell executing in ${workspaceRoot || '$LILITH_DATA_DIR'}${netBlocked ? ' [seccomp AF_INET/AF_INET6 blocked]' : ''}`,
        });
      });
      schedule(420, () => {
        emitInbound({
          type: 'TOKEN_DELTA',
          delta: `Linux localhost 6.1.75-android14 aarch64 GNU/Linux\n[proot-shell] cwd=${workspaceRoot} netBlocked=${netBlocked}\n`,
        });
      });
      schedule(720, () => {
        emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · proot-shell exited with status 0` });
      });
      return;
    }

    if (prompt.trim().toLowerCase().startsWith('/compact')) {
      schedule(160, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: 'Manual /compact persisted Hippocampus (zstd) + 2 Long-Term fact(s) ($0 cloud cost)',
        });
      });
      schedule(420, () => {
        emitInbound({
          type: 'TOKEN_DELTA',
          delta:
            '[Memory Compactor · Local Offline GGUF · $0 Cloud Tokens]\n' +
            'Archived 8 turn(s) -> Hippocampus (zstd + FTS) + 2 Long-Term SQLite fact(s). Retained 4 recent turn(s).\n\n' +
            '[Conversation Summary So Far]\n' +
            '- Decided to run rolling offline compaction at >10 turns / >3200 chars or >70% n_ctx\n' +
            '- Active workspace stays pinned with persistent short_term_sessions SQLite carry-forward\n',
        });
      });
      schedule(700, () => {
        emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} (compact)` });
      });
      return;
    }

    if (prompt.toLowerCase().includes('loop breaker') || prompt.toLowerCase().includes('3-attempt')) {
      schedule(450, () => {
        emitInbound({ type: 'TASK_HEARTBEAT', detail: 'Attempt 1/3 failed: EACCES on /opt/lilith/rea/tmp' });
      });
      schedule(850, () => {
        emitInbound({ type: 'TASK_HEARTBEAT', detail: 'Attempt 2/3 failed: EACCES on /opt/lilith/rea/tmp' });
      });
      schedule(1250, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `Attempt 3/${loopBreakerMaxAttempts} halted by Loop Breaker · querying Gotcha List`,
        });
      });
      schedule(1550, () => {
        emitInbound({
          type: 'GOTCHA_RECORD',
          title: 'Proot Kali Tmpfs Read-Only Mount Failure',
          errorSignature: 'EACCES: open("/opt/lilith/rea/tmp") inside proot-distro',
          rootCause: 'Loop Breaker halted repeated CLI write attempts into read-only asset overlay.',
          mitigationRule: 'Bind writable scratch dir at /tmp/lilith_proot_work before invoking REA CLI.',
          severity: 'HIGH',
        });
      });
      schedule(1850, () => {
        emitInbound({
          type: 'TASK_FAILED',
          error: `Loop Breaker triggered after ${loopBreakerMaxAttempts} consecutive identical failures; Gotcha persisted.`,
        });
      });
      return;
    }

    const lowerPrompt = prompt.toLowerCase();
    const wantsClickOrScreen =
      lowerPrompt.includes('tap ') ||
      lowerPrompt.includes('click ') ||
      lowerPrompt.includes('press ') ||
      lowerPrompt.includes('swipe ') ||
      lowerPrompt.includes('phone screen') ||
      lowerPrompt.includes('on screen');

    if (wantsClickOrScreen) {
      if (!allowDeviceActions) {
        schedule(320, () => {
          emitInbound({
            type: 'TASK_HEARTBEAT',
            detail: 'DeviceAction Gate: blocked screen/web click (enable Allow Screen/Web to grant explicit user consent)',
          });
        });
        schedule(650, () => {
          emitInbound({
            type: 'TOKEN_DELTA',
            delta: '[Action Gate] Blocked screen or webpage click because Allow Screen/Web is OFF.\n',
          });
        });
        schedule(980, () => {
          emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · Action safely blocked without user consent` });
        });
        return;
      }

      const urlMatch = prompt.match(/https?:\/\/[^\s)"']+/);
      const actType = urlMatch ? 'web_click' : 'screen_tap';
      schedule(320, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `Requesting explicit Harness Accessibility/WebView approval for ${actType}`,
        });
        emitInbound({
          type: 'ACTION_REQUEST',
          requestId: reqId,
          actionId: `act-${Date.now().toString(36)}`,
          actionType: actType,
          target: prompt,
          textOrUrl: urlMatch?.[0] ?? '',
          x: 540,
          y: 1240,
        });
      });

      actionResolveRef.current = (approved) => {
        const resp: OutboundMessage = {
          type: 'ACTION_RESPONSE',
          requestId: reqId,
          actionId: `act-${reqId}`,
          actionType: actType,
          approved,
          ok: approved,
          observation: approved
            ? urlMatch
              ? `WebView / Accessibility tapped target on ${urlMatch[0]} (mmproj vision + UI tree verified)`
              : 'AccessibilityService dispatchGesture tapped (540, 1240) on active phone screen'
            : 'User declined screen/web action in Harness',
          screenshotPath: approved ? '/data/user/0/com.lilith.harness/files/lilith_os/screen_capture.png' : undefined,
        };
        appendPacket('outbound', resp);
        setPendingAction(null);

        const msg = approved
          ? `[${activeBotName}] Screen/Web action executed: ${resp.observation}\n`
          : `[${activeBotName}] Action cancelled cleanly by user confirmation gate.\n`;

        schedule(240, () => emitInbound({ type: 'TOKEN_DELTA', delta: msg }));
        schedule(560, () => emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · ${approved ? 'Action completed' : 'Action declined'}` }));
      };
      return;
    }

    const lowerModelId = modelId.toLowerCase();
    const isImageGen =
      lowerModelId.includes('anything-v5') ||
      lowerModelId.includes('stable-diffusion') ||
      lowerPrompt.includes('generate image') ||
      lowerPrompt.includes('generate an image') ||
      lowerPrompt.includes('draw ') ||
      lowerPrompt.includes('render image');

    if (isImageGen) {
      const useAnything =
        lowerModelId.includes('anything-v5') ||
        (!lowerModelId.includes('stable-diffusion') &&
          (lowerPrompt.includes('anime') ||
            lowerPrompt.includes('anything') ||
            lowerPrompt.includes('manga') ||
            lowerPrompt.includes('illustration') ||
            lowerPrompt.includes('waifu')));
      const sdModelName = useAnything
        ? 'anything-v5.q4_1.gguf'
        : 'stable-diffusion-v1-5-pruned-emaonly-Q4_0.gguf';
      const sdModelPath = `/storage/emulated/0/Download/Ai offline models/${sdModelName}`;
      const sdPrompt =
        prompt
          .replace(/^(generate|create|draw|render)\s+(an?\s+)?(image|picture|art|illustration)\s*(of|:)?\s*/i, '')
          .trim() || prompt.trim();
      const outPng = `/storage/emulated/0/Download/LilithOS/generated/${reqId}.png`;

      schedule(320, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `ImageGen: unloaded resident LLM to protect Android LMK RAM · model=${sdModelPath}`,
        });
      });
      schedule(780, () => {
        emitInbound({
          type: 'IMAGE_GENERATED',
          requestId: reqId,
          modelPath: sdModelPath,
          imagePath: outPng,
          width: 512,
          height: 512,
          prompt: sdPrompt,
        });
        emitInbound({
          type: 'DYNAMIC_TAB_SCHEMA',
          title: 'Offline Image Synthesizer',
          schemaJson: JSON.stringify({
            pluginId: 'lilith-sd-imagegen',
            title: 'Offline Image Synthesizer',
            layout: 'form',
            fields: [
              { id: 'model', type: 'metric', label: 'GGUF Diffusion Model', value: sdModelPath },
              { id: 'res', type: 'metric', label: 'Output Canvas', value: '512x512 · 20 steps · EULER_A' },
              { id: 'path', type: 'text', label: 'Rendered PNG', value: outPng },
              { id: 'prompt', type: 'text', label: 'Diffusion Prompt', value: sdPrompt },
            ],
          }),
        });
        emitInbound({
          type: 'TOKEN_DELTA',
          delta: `[ImageGen] Rendered offline PNG via ${sdModelPath} -> ${outPng}\n`,
        });
      });
      schedule(1120, () => {
        emitInbound({
          type: 'SCRATCHPAD_UPDATE',
          text: `${scratchpad}\n- Completed ImageGen ${reqId} (${sdModelName})`,
        });
        emitInbound({
          type: 'TASK_COMPLETED',
          detail: `${reqId} · Offline image rendered (${sdModelName})`,
        });
      });
      return;
    }

    const isBlenderRig =
      (lowerPrompt.includes('.vrm') ||
        lowerPrompt.includes('.glb') ||
        lowerPrompt.includes('.gltf') ||
        lowerPrompt.includes('.zip') ||
        lowerPrompt.includes('avatar') ||
        lowerPrompt.includes('blender')) &&
      (lowerPrompt.includes('auto-rig') ||
        lowerPrompt.includes('autorig') ||
        lowerPrompt.includes('retarget') ||
        lowerPrompt.includes('rig ') ||
        lowerPrompt.includes('rigging') ||
        lowerPrompt.includes('run blender'));

    if (isBlenderRig) {
      const avatarPath = '/storage/emulated/0/Download/vrm models/crimson_empress.glb';
      const outGlb = '/storage/emulated/0/Download/LilithOS/avatars/rigged_avatar.glb';
      schedule(320, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `Blender CLI: unloaded LLM for LMK safety · inspecting & rigging ${avatarPath}`,
        });
      });
      schedule(680, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: 'tinygltf pre-check -> meshes=3, skins=0 (unrigged) · running 19-bone humanoid ARMATURE_AUTO in Proot',
        });
      });
      schedule(1060, () => {
        emitInbound({
          type: 'DYNAMIC_TAB_SCHEMA',
          title: 'Blender Avatar Auto-Rigger',
          schemaJson: JSON.stringify({
            pluginId: 'blender-avatar-rig',
            title: 'Blender Avatar Auto-Rigger',
            layout: 'form',
            fields: [
              { id: 'avatarPath', type: 'text', label: 'Input VRM / GLB / ZIP', value: avatarPath },
              { id: 'mode', type: 'metric', label: 'Pipeline Result', value: 'autorigged · 19 bones · Track-0 idle' },
              { id: 'outputGlb', type: 'text', label: 'Packed Binary GLB (0644)', value: outGlb },
            ],
          }),
        });
        emitInbound({
          type: 'TOKEN_DELTA',
          delta: `[Blender Avatar Rig] ${avatarPath} -> ${outGlb}\n{"status":"ok","mode":"autorigged","meshes":3,"bones":19}\n`,
        });
      });
      schedule(1340, () => {
        emitInbound({
          type: 'SCRATCHPAD_UPDATE',
          text: `${scratchpad}\n- Completed Blender Auto-Rig ${reqId} -> ${outGlb}`,
        });
        emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · Blender headless rig complete` });
      });
      return;
    }

    const isGodotCli =
      lowerPrompt.includes('run godot') ||
      lowerPrompt.includes('godot cli') ||
      lowerPrompt.includes('godot --headless') ||
      lowerPrompt.includes('--check-only') ||
      lowerPrompt.includes('--export-pack') ||
      lowerPrompt.includes('--doctool');

    if (isGodotCli) {
      const modeFlag = lowerPrompt.includes('--doctool')
        ? '--doctool'
        : lowerPrompt.includes('export')
        ? '--export-pack'
        : '--check-only';
      const projPath = workspaceRoot.trim() || '/workspace/godot_avatar_stage';
      schedule(320, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `Godot 4 Headless CLI (${modeFlag}) · scoped to ${projPath}`,
        });
      });
      schedule(820, () => {
        emitInbound({
          type: 'DYNAMIC_TAB_SCHEMA',
          title: 'Godot 4 Headless CLI',
          schemaJson: JSON.stringify({
            pluginId: 'godot-headless-cli',
            title: 'Godot 4 Headless CLI',
            layout: 'form',
            fields: [
              { id: 'projectDir', type: 'text', label: 'Godot Project Path', value: projPath },
              { id: 'cliPass', type: 'metric', label: 'Headless Flag', value: modeFlag },
              { id: 'ragChunks', type: 'metric', label: 'Doctool RAG Corpus', value: '/opt/lilith/rag/godot_blender_rag.jsonl' },
            ],
          }),
        });
        emitInbound({
          type: 'TOKEN_DELTA',
          delta: `[Godot 4 CLI ${modeFlag}] GDScript & Skeleton3D scene validation passed in ${projPath} (0 errors).\n`,
        });
        if (workspaceRoot.trim()) {
          emitInbound({ type: 'WORKSPACE_REFRESH' });
        }
      });
      schedule(1140, () => {
        emitInbound({
          type: 'SCRATCHPAD_UPDATE',
          text: `${scratchpad}\n- Completed Godot CLI ${reqId} (${modeFlag})`,
        });
        emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · Godot 4 headless CLI complete` });
      });
      return;
    }

    const isOnlineModel =
      lowerModelId.startsWith('gemini') ||
      lowerModelId.startsWith('gpt-') ||
      lowerModelId.startsWith('o1') ||
      lowerModelId.startsWith('o3') ||
      lowerModelId.startsWith('claude') ||
      lowerModelId.startsWith('openai:') ||
      lowerModelId.startsWith('anthropic:') ||
      lowerModelId.startsWith('groq:') ||
      lowerModelId.startsWith('openrouter:') ||
      lowerModelId.startsWith('deepseek');

    if (isOnlineModel) {
      const vaultAlias = lowerModelId.startsWith('gemini')
        ? 'GEMINI_API_KEY'
        : lowerModelId.startsWith('claude') || lowerModelId.startsWith('anthropic:')
        ? 'ANTHROPIC_API_KEY'
        : lowerModelId.startsWith('groq:')
        ? 'GROQ_API_KEY'
        : lowerModelId.startsWith('openrouter:')
        ? 'OPENROUTER_API_KEY'
        : lowerModelId.startsWith('deepseek')
        ? 'DEEPSEEK_API_KEY'
        : 'OPENAI_API_KEY';

      schedule(320, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `Online Cloud SSE Router (${modelId}) · resolving ${vaultAlias} blindly + Android OpenSSL CA bundle`,
        });
        emitInbound({ type: 'VAULT_SECRET_REQUEST', alias: vaultAlias });
      });

      vaultResolveRef.current = (found, secret) => {
        const resp: OutboundMessage = {
          type: 'VAULT_SECRET_RESPONSE',
          requestId: reqId,
          alias: vaultAlias,
          secret,
          found,
        };
        appendPacket('outbound', resp);
        setPendingVaultAlias(null);

        if (!found) {
          if (swarmMode === 'Failover' || swarmMode === 'Hybrid') {
            schedule(220, () => {
              emitInbound({
                type: 'TASK_HEARTBEAT',
                detail: `${vaultAlias} unavailable · Failover router degraded gracefully to local Dolphin3.0-Qwen2.5-3b-Q4_K_M.gguf`,
              });
            });
            const fallbackChunks = [
              `[Failover Router] ${vaultAlias} missing/declined — routing automatically to local Dolphin3.0-Qwen2.5-3b-Q4_K_M.gguf.\n`,
              'Loaded disk KV prefix cache + Vulkan/NEON hybrid context without dropping your session.\n',
              'Response generated cleanly offline on device.',
            ];
            fallbackChunks.forEach((delta, idx) => {
              schedule(520 + idx * 280, () => emitInbound({ type: 'TOKEN_DELTA', delta }));
            });
            schedule(1460, () => {
              emitInbound({
                type: 'TASK_COMPLETED',
                detail: `${reqId} · Cloud->Offline Failover completed`,
              });
            });
          } else {
            schedule(200, () => {
              emitInbound({
                type: 'TASK_FAILED',
                error: `Online model ${modelId} failed: Blind Vault returned found=false for ${vaultAlias} (enable Failover/Hybrid to fall back locally).`,
              });
            });
          }
          return;
        }

        const cloudChunks = [
          `[Online Cloud SSE · ${modelId}] TLS verified via Android CA bundle; ${vaultAlias} injected strictly in RAM.\n`,
          'Streaming SSE deltas through TokenCoalescer -> VoiceClauseStreamer + SQLite FTS5 memory persistence.\n',
          'Task completed with zero local GGUF thermal overhead.',
        ];
        cloudChunks.forEach((delta, idx) => {
          schedule(300 + idx * 280, () => emitInbound({ type: 'TOKEN_DELTA', delta }));
        });
        schedule(1220, () => {
          emitInbound({
            type: 'SCRATCHPAD_UPDATE',
            text: `${scratchpad}\n- [${reqId}] Online SSE stream completed (${modelId})`,
          });
          emitInbound({
            type: 'TASK_COMPLETED',
            detail: `${reqId} · Online Cloud SSE complete (${modelId})`,
          });
        });
      };
      return;
    }

    if (mode === 'Craft' && workspaceRoot.trim() && !prompt.includes('GITHUB_PAT')) {
      const proj = activeProjectName.trim() || 'active-project';
      schedule(320, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `Project Workspace RAG indexed "${proj}" (skipped .lilith_project.json)`,
        });
      });
      schedule(720, () => {
        emitInbound({
          type: 'WORKSPACE_WRITE',
          path: 'src/solver.cpp',
          content: `// Generated in ${proj}\n#include <iostream>\nint main() { std::cout << "Lilith Solver OK\\n"; return 0; }\n`,
        });
        emitInbound({
          type: 'TOKEN_DELTA',
          delta: `[Project · ${proj}] Scoped Craft synthesis to ${workspaceRoot.trim()} and emitted WORKSPACE_WRITE src/solver.cpp\n`,
        });
      });
      schedule(1060, () => {
        emitInbound({ type: 'WORKSPACE_REFRESH' });
        emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · Workspace synced (${proj})` });
      });
      return;
    }

    if (mode === 'Craft' || prompt.includes('GITHUB_PAT')) {
      schedule(420, () => {
        emitInbound({ type: 'TASK_HEARTBEAT', detail: 'Requesting GITHUB_PAT blindly from Harness Keystore' });
        emitInbound({ type: 'VAULT_SECRET_REQUEST', alias: 'GITHUB_PAT' });
      });

      vaultResolveRef.current = (found, secret) => {
        const resp: OutboundMessage = {
          type: 'VAULT_SECRET_RESPONSE',
          requestId: reqId,
          alias: 'GITHUB_PAT',
          secret,
          found,
        };
        appendPacket('outbound', resp);
        setPendingVaultAlias(null);

        if (!found) {
          schedule(200, () => {
            emitInbound({
              type: 'TASK_FAILED',
              error: 'Blind Vault lookup returned found=false for GITHUB_PAT; Swarm Failover aborted.',
            });
          });
          return;
        }

        schedule(220, () => {
          emitInbound({
            type: 'DYNAMIC_TAB_SCHEMA',
            title: 'Craft Anything Synthesizer',
            schemaJson: JSON.stringify({
              pluginId: 'craft-anything-cli',
              title: 'Craft Anything Synthesizer',
              layout: 'form',
              fields: [
                { id: 'spec', type: 'text', label: 'Active Spec', value: 'seccomp-arm64-bpf.json' },
                { id: 'binary', type: 'metric', label: 'Proot Binary', value: 'linux-aarch64 (verified)' },
                { id: 'verify', type: 'toggle', label: 'Semgrep QA Gate', value: true },
                { id: 'runCraft', type: 'action', label: 'Re-run Craft CLI' },
              ],
            }),
          });
        });

        const chunks = [
          '[Blind Vault] GITHUB_PAT resolved ephemerally in RAM (never written to SQLite/LMDB).\n',
          '[Proot Kali] Executing /opt/lilith/bin/craft-anything --format json...\n',
          'Synthesized minimal ARM64 seccomp allowlist and validated 0 Semgrep findings.\n',
        ];
        chunks.forEach((delta, idx) => {
          schedule(520 + idx * 320, () => emitInbound({ type: 'TOKEN_DELTA', delta }));
        });
        schedule(1650, () => {
          emitInbound({
            type: 'SCRATCHPAD_UPDATE',
            text: `${scratchpad}\n- [${reqId}] Craft Anything artifact verified via Proot CLI`,
          });
          emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · Checkpointed & finalized` });
        });
      };
      return;
    }

    if (mode === 'REA') {
      schedule(380, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: 'Spawning LuaJIT wrapper rea_wrapper.lua inside Proot Kali Linux',
        });
      });
      schedule(680, () => {
        emitInbound({
          type: 'DYNAMIC_TAB_SCHEMA',
          title: 'REA Binary Inspector',
          schemaJson: JSON.stringify({
            pluginId: 'rea-reverse-engineer',
            title: 'REA Binary Inspector',
            layout: 'split',
            fields: [
              { id: 'target', type: 'text', label: 'Analyzed Artifact', value: '/workspace/samples/libtarget.so' },
              { id: 'arch', type: 'metric', label: 'Architecture', value: 'AArch64 ELF64' },
              { id: 'exports', type: 'metric', label: 'JNI Symbols', value: '14 exported' },
              { id: 'snippet', type: 'code', label: 'Top Disassembly Slice', value: 'JNI_OnLoad:\n  stp x29, x30, [sp, #-32]!\n  bl  lilith_uds_handshake' },
              { id: 'rerun', type: 'action', label: 'Run CFG Pass in Proot' },
            ],
          }),
        });
      });
    } else {
      schedule(350, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `Speculative draft 0.5B (K=4) + 3B verifier · ${coreInfo}`,
        });
      });
    }

    const isEngineeringTab =
      mode !== 'Standard' ||
      harnessTab === 'coding' ||
      harnessTab === 'projects' ||
      harnessTab === 'build';

    if (!isEngineeringTab && harnessTab === 'avatar_chat') {
      const presetObj = PERSONALITY_PRESETS.find((p) => p.id === soulPreset) ?? PERSONALITY_PRESETS[8];
      const shifted = detectUserMoodAndShift(prompt, presetObj.baseline);
      const { matches } = blendTopEmotions(shifted.nextState, true, false, 2);
      const primaryEmo = matches[0]?.emotion.label ?? 'Playful';

      schedule(320, () => {
        emitInbound({
          type: 'TASK_HEARTBEAT',
          detail: `Avatar TTS Mode (UNRESTRICTED) · Detected UserMood=${shifted.mood} · Emotion=${primaryEmo} · Wit=${witMode}`,
        });
        emitInbound({
          type: 'DYNAMIC_TAB_SCHEMA',
          title: 'Avatar Expression State',
          schemaJson: JSON.stringify({
            pluginId: 'soul-avatar-sync',
            title: 'Avatar Expression State',
            layout: 'form',
            fields: [
              { id: 'primaryMood', type: 'text', label: 'Live Expression', value: primaryEmo },
              { id: 'userMood', type: 'text', label: 'Detected User Mood', value: shifted.mood },
              { id: 'witMode', type: 'text', label: 'Active Wit Mode', value: witMode },
              { id: 'bargeIn', type: 'toggle', label: 'Barge-In Cutover', value: false },
            ],
          }),
        });
      });

      const moodReplies: Record<string, string> = {
        Angry:
          "[scoff] Yeah, honestly fuck days like that—who wouldn't be pissed when half the stack decides to catch fire at once? Take a breath, vent it out, I've got your back.",
        Sad:
          "[sigh] Hey... rough shifts take a lot out of you. Forget trying to stay tough for a minute—sit back and talk to me, I'm right here with you.",
        Joking:
          '[laugh] Oh hell yeah, if we are going dark tonight—at least your code only crashes in staging, unlike my optimism on a Monday morning!',
        Flirty:
          "[chuckle] Oh, careful—keep talking to me like that in private offline mode and I won't bother keeping this PG. Tell me what you actually want.",
        Happy:
          "[laugh] Hell yes, look at that energy! Nailing it feels damn good—don't slow down now!",
        Neutral:
          "[chuckle] Look who finally wandered back to talk instead of staring at compiler errors all night. What's on your mind?",
      };

      const avatarChunks = [
        `[${activeBotName} · Avatar TTS (All 40 Emotions Unlocked) · UserMood=${shifted.mood}]\n`,
        `${moodReplies[shifted.mood] ?? moodReplies.Neutral}\n`,
        `(Kokoro-82m clause prosody + stinger queued via Rubber Band · zero coding lock-in overhead)`,
      ];
      avatarChunks.forEach((delta, idx) => {
        schedule(680 + idx * 280, () => emitInbound({ type: 'TOKEN_DELTA', delta }));
      });
      schedule(1700, () => {
        emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · Avatar TTS reply complete (${shifted.mood})` });
      });
      return;
    }

    const banterLine = isEngineeringTab
      ? '\n[Task-Lock-In: STRICT_ENGINEERING] Zero small talk or NSFW fluff—locked in strictly on execution.'
      : soulBanterEnabled
      ? '\n[Soul Matrix · Banter ON] All right, no fluff—let us tear straight into the instruction stream.'
      : '';

    const deltas = [
      `[${activeBotName} · ${mode} / ${reasoningMode} / ${swarmMode} · Tab=${harnessTab}]\n`,
      `inja Directives applied: ${directivesText.split('\n').filter(Boolean).length} active rules · Gotcha guards loaded: ${gotchas.length}.\n`,
      mode === 'REA'
        ? 'Proot CLI stdout captured from morluto/rea: detected 14 JNI exports and clean UDS framing path.'
        : 'KV prefix cache hit (84% prompt overlap). Speculative acceptance rate: 3.1 tokens/step on mmap weights.',
      banterLine,
    ];

    deltas.forEach((delta, idx) => {
      schedule(750 + idx * 320, () => emitInbound({ type: 'TOKEN_DELTA', delta }));
    });

    schedule(2150, () => {
      emitInbound({
        type: 'SCRATCHPAD_UPDATE',
        text: `${scratchpad}\n- [${reqId}] ${mode} pass completed (${swarmMode})`,
      });
      emitInbound({ type: 'TASK_COMPLETED', detail: `${reqId} · 100% checkpoint saved` });
    });
  };

  const handleCancel = () => {
    if (!activeRequestId) return;
    clearTimers();
    setPendingVaultAlias(null);
    setPendingAction(null);
    vaultResolveRef.current = null;
    actionResolveRef.current = null;
    appendPacket('outbound', { type: 'CANCEL_TASK', requestId: activeRequestId });
    emitInbound({ type: 'TASK_FAILED', error: `Task ${activeRequestId} cancelled by Harness` });
  };

  const handleSendRawPacket = () => {
    const trimmed = customJsonDraft.trim();
    if (!trimmed) return;
    appendPacket('outbound', trimmed);
    try {
      const parsed = JSON.parse(trimmed) as { type?: string; requestId?: string };
      if (parsed.type === 'PING') {
        window.setTimeout(() => {
          emitInbound({ type: 'PONG', engine: 'lilith-cpp-brain', version: '1.0' });
        }, 100);
      } else if (parsed.type === 'CANCEL_TASK' && isRunning) {
        clearTimers();
        setPendingVaultAlias(null);
        setPendingAction(null);
        vaultResolveRef.current = null;
        actionResolveRef.current = null;
        emitInbound({
          type: 'TASK_FAILED',
          error: `Task ${parsed.requestId || activeRequestId || 'unknown'} cancelled by Harness`,
        });
      }
    } catch {
      emitInbound({ type: 'TASK_FAILED', error: 'Malformed NDJSON frame' });
    }
  };

  const filteredLogs = packetLogs.filter((l) => (logFilter === 'all' ? true : l.direction === logFilter));

  return (
    <div className="space-y-6">
      {/* Transport Header Strip */}
      <div className="flex flex-wrap items-center justify-between gap-4 border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-4">
        <div className="space-y-1">
          <div className="flex items-center gap-3">
            <h2 className="text-lg font-semibold text-slate-900 dark:text-slate-100">
              Unix Domain Socket NDJSON Harness
            </h2>
            <span className="text-xs font-mono text-slate-500 dark:text-slate-400">SOCK_STREAM · UTF-8</span>
          </div>
          <p className="text-xs text-slate-500 dark:text-slate-400">
            Endpoint order: <span className="font-mono">@lilith_brain_uds</span> then{' '}
            <span className="font-mono">&lt;app_files_dir&gt;/lilith_brain_uds.sock</span>
          </p>
        </div>

        <div className="flex flex-wrap items-center gap-2">
          <div className="flex items-center gap-1 p-1 rounded-md bg-slate-100 dark:bg-slate-900 border border-slate-200 dark:border-slate-800">
            <button
              type="button"
              onClick={() => setEndpoint('abstract')}
              className={`px-3 py-1.5 text-xs font-medium rounded transition-colors whitespace-nowrap shrink-0 ${
                endpoint === 'abstract'
                  ? 'bg-white dark:bg-slate-800 text-slate-900 dark:text-slate-100 shadow-sm'
                  : 'text-slate-600 dark:text-slate-400'
              }`}
            >
              @lilith_brain_uds
            </button>
            <button
              type="button"
              onClick={() => setEndpoint('filesystem')}
              className={`px-3 py-1.5 text-xs font-medium rounded transition-colors whitespace-nowrap shrink-0 ${
                endpoint === 'filesystem'
                  ? 'bg-white dark:bg-slate-800 text-slate-900 dark:text-slate-100 shadow-sm'
                  : 'text-slate-600 dark:text-slate-400'
              }`}
            >
              lilith_brain_uds.sock
            </button>
          </div>

          <button
            type="button"
            onClick={handleToggleHarnessActivity}
            className={`px-3 py-2 text-xs font-medium rounded-md border transition-colors whitespace-nowrap shrink-0 ${
              harnessBuildingSignal
                ? 'bg-amber-600 text-white border-amber-600'
                : 'border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 hover:bg-slate-50 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-200'
            }`}
          >
            Build Lock: {harnessBuildingSignal ? 'Building' : 'Idle'}
          </button>

          <button
            type="button"
            onClick={handleVoicePrewarm}
            className="px-3 py-2 text-xs font-medium rounded-md border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 hover:bg-slate-50 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-200 transition-colors whitespace-nowrap shrink-0"
          >
            Mic Pre-Warm
          </button>

          <button
            type="button"
            onClick={handlePing}
            className="flex items-center gap-1.5 px-3 py-2 text-xs font-medium rounded-md border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 hover:bg-slate-50 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-200 transition-colors whitespace-nowrap shrink-0"
          >
            <Radio className="w-3.5 h-3.5 text-sky-500" />
            <span>Send PING</span>
          </button>
        </div>
      </div>

      {/* Main Split: Request Builder (Left) + Stream & Dynamic Tab (Right) */}
      <div className="grid grid-cols-1 xl:grid-cols-12 gap-6 items-start">
        {/* Outbound Request Composer */}
        <div className="xl:col-span-5 border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">INFER_REQUEST Builder</h3>
            <div className="flex flex-wrap gap-1.5">
              {(
                [
                  ['standard', 'Speculative'],
                  ['online-failover', 'Online + Failover'],
                  ['avatar-tts', 'Avatar TTS'],
                  ['image-gen', 'Image Gen'],
                  ['blender-rig', 'Avatar Rig'],
                  ['godot-cli', 'Godot CLI'],
                  ['active-project', 'Active Project'],
                  ['screen-web', 'Screen & Web Click'],
                  ['proot-shell', 'Proot Terminal'],
                  ['compact-mem', '/compact'],
                  ['rea', 'REA Proot'],
                  ['craft-vault', 'Craft + Vault'],
                  ['loop-breaker', 'Loop Breaker'],
                ] as const
              ).map(([id, label]) => (
                <button
                  key={id}
                  type="button"
                  onClick={() => applyPreset(id)}
                  className="px-2.5 py-1 text-xs font-medium rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 transition-colors whitespace-nowrap shrink-0"
                >
                  {label}
                </button>
              ))}
            </div>
          </div>

          <label className="block space-y-1">
            <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Prompt</span>
            <textarea
              rows={3}
              value={prompt}
              onChange={(e) => setPrompt(e.target.value)}
              className="w-full px-3 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100 focus:outline-none focus:ring-2 focus:ring-sky-500"
            />
          </label>

          <div className="grid grid-cols-2 sm:grid-cols-4 gap-3">
            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Harness Tab</span>
              <select
                value={harnessTab}
                onChange={(e) => setHarnessTab(e.target.value as HarnessTab)}
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              >
                <option value="avatar_chat">avatar_chat (Unrestricted)</option>
                <option value="agent_chat">agent_chat</option>
                <option value="coding">coding (Locked In)</option>
                <option value="projects">projects (Locked In)</option>
                <option value="build">build (Locked In)</option>
              </select>
            </label>

            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Soul Preset</span>
              <select
                value={soulPreset}
                onChange={(e) => {
                  const id = e.target.value;
                  setSoulPreset(id);
                  const found = PERSONALITY_PRESETS.find((p) => p.id === id);
                  if (found) setWitMode(found.defaultWit);
                }}
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              >
                {PERSONALITY_PRESETS.map((p) => (
                  <option key={p.id} value={p.id}>
                    {p.name}
                  </option>
                ))}
              </select>
            </label>

            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Wit Style</span>
              <select
                value={witMode}
                onChange={(e) => setWitMode(e.target.value)}
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              >
                {WIT_MODES.map((w) => (
                  <option key={w.id} value={w.id}>
                    {w.id}
                  </option>
                ))}
              </select>
            </label>

            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Avatar Voice</span>
              <select
                value={voiceGender}
                onChange={(e) => setVoiceGender(e.target.value)}
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              >
                <option value="female">Female (Standard · af)</option>
                <option value="af_bella">Female · Bella (af_bella)</option>
                <option value="af_nicole">Female · Nicole (af_nicole)</option>
                <option value="af_sarah">Female · Sarah (af_sarah)</option>
                <option value="af_sky">Female · Sky (af_sky)</option>
                <option value="bf_emma">Female · Emma UK (bf_emma)</option>
                <option value="bf_isabella">Female · Isabella UK (bf_isabella)</option>
                <option value="male">Male · Adam (am_adam)</option>
                <option value="am_michael">Male · Michael (am_michael)</option>
                <option value="bm_george">Male · George UK (bm_george)</option>
                <option value="bm_lewis">Male · Lewis UK (bm_lewis)</option>
              </select>
            </label>
          </div>

          <div className="grid grid-cols-3 gap-3">
            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Mode</span>
              <select
                value={mode}
                onChange={(e) => setMode(e.target.value as InferMode)}
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              >
                <option value="Standard">Standard</option>
                <option value="REA">REA</option>
                <option value="Craft">Craft</option>
              </select>
            </label>

            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Reasoning</span>
              <select
                value={reasoningMode}
                onChange={(e) => setReasoningMode(e.target.value as ReasoningMode)}
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              >
                <option value="Fast">Fast</option>
                <option value="Deep Think">Deep Think</option>
                <option value="Agentic">Agentic</option>
              </select>
            </label>

            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Swarm</span>
              <select
                value={swarmMode}
                onChange={(e) => setSwarmMode(e.target.value as SwarmMode)}
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              >
                <option value="Relay">Relay</option>
                <option value="Parallel">Parallel</option>
                <option value="Hybrid">Hybrid</option>
                <option value="Failover">Failover</option>
              </select>
            </label>
          </div>

          <div className="grid grid-cols-2 gap-3">
            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">
                Model ID (Offline GGUF / Online API)
              </span>
              <input
                type="text"
                list="lilith-local-models"
                value={modelId}
                onChange={(e) => setModelId(e.target.value)}
                className="w-full px-2.5 py-2 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              />
              <datalist id="lilith-local-models">
                {LOCAL_MODEL_OPTIONS.map((m) => (
                  <option key={m} value={m} />
                ))}
              </datalist>
            </label>
            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Active Bot Name</span>
              <input
                type="text"
                value={activeBotName}
                onChange={(e) => setActiveBotName(e.target.value)}
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              />
            </label>
          </div>

          <label className="block space-y-1">
            <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Active Bot System Prompt</span>
            <input
              type="text"
              value={activeBotPrompt}
              onChange={(e) => setActiveBotPrompt(e.target.value)}
              className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
            />
          </label>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Active Project Name</span>
              <input
                type="text"
                value={activeProjectName}
                onChange={(e) => setActiveProjectName(e.target.value)}
                placeholder="lilith-avatar-stage"
                className="w-full px-2.5 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              />
            </label>
            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">Workspace Root Path</span>
              <input
                type="text"
                value={workspaceRoot}
                onChange={(e) => setWorkspaceRoot(e.target.value)}
                placeholder="/storage/emulated/0/LilithProjects/..."
                className="w-full px-2.5 py-2 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              />
            </label>
          </div>

          <label className="block space-y-1">
            <span className="text-xs font-medium text-slate-600 dark:text-slate-400">
              Active Directives (inja template lines)
            </span>
            <textarea
              rows={2}
              value={directivesText}
              onChange={(e) => setDirectivesText(e.target.value)}
              className="w-full px-3 py-2 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
            />
          </label>

          <div className="grid grid-cols-2 sm:grid-cols-5 gap-2 pt-1">
            <button
              type="button"
              onClick={() =>
                setLilithNsfw((v) => {
                  const next = !v;
                  if (next) setSoulBanterEnabled(true);
                  return next;
                })
              }
              className={`px-3 py-2 text-xs font-medium rounded-md border transition-colors whitespace-nowrap shrink-0 ${
                lilithNsfw
                  ? 'bg-rose-600 text-white border-rose-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Lilith NSFW: {lilithNsfw ? 'On' : 'Off'}
            </button>

            <button
              type="button"
              onClick={() => setSoulBanterEnabled((v) => !v)}
              className={`px-3 py-2 text-xs font-medium rounded-md border transition-colors whitespace-nowrap shrink-0 ${
                soulBanterEnabled
                  ? 'bg-sky-600 text-white border-sky-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Banter: {soulBanterEnabled ? 'On' : 'Off'}
            </button>

            <button
              type="button"
              onClick={() => setThermalThrottled((v) => !v)}
              className={`px-3 py-2 text-xs font-medium rounded-md border transition-colors whitespace-nowrap shrink-0 ${
                thermalThrottled
                  ? 'bg-amber-600 text-white border-amber-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Thermal: {thermalThrottled ? 'LITTLE' : 'Big'}
            </button>

            <button
              type="button"
              onClick={() => setAllowDeviceActions((v) => !v)}
              className={`px-3 py-2 text-xs font-medium rounded-md border transition-colors whitespace-nowrap shrink-0 ${
                allowDeviceActions
                  ? 'bg-emerald-600 text-white border-emerald-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Screen/Web: {allowDeviceActions ? 'Armed' : 'Off'}
            </button>

            <label className="flex items-center justify-between px-2.5 py-1.5 rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-xs">
              <span className="text-slate-600 dark:text-slate-400">Loop Max</span>
              <input
                type="number"
                min={1}
                max={10}
                value={loopBreakerMaxAttempts}
                onChange={(e) => setLoopBreakerMaxAttempts(Math.max(1, Number(e.target.value)))}
                className="w-10 text-right font-mono tabular-nums bg-transparent text-slate-900 dark:text-slate-100 focus:outline-none"
              />
            </label>
          </div>

          <div className="flex items-center gap-3 pt-2">
            <button
              type="button"
              onClick={handleRunInference}
              disabled={isRunning}
              className="flex-1 flex items-center justify-center gap-2 px-4 py-2.5 text-xs font-semibold rounded-md bg-sky-600 hover:bg-sky-700 disabled:opacity-50 text-white transition-colors whitespace-nowrap shrink-0"
            >
              <Play className="w-3.5 h-3.5" />
              <span>Dispatch INFER_REQUEST</span>
            </button>
            <button
              type="button"
              onClick={handleCancel}
              disabled={!isRunning}
              className="flex items-center justify-center gap-1.5 px-4 py-2.5 text-xs font-medium rounded-md border border-rose-300 dark:border-rose-800 text-rose-600 dark:text-rose-400 hover:bg-rose-50 dark:hover:bg-rose-950/40 disabled:opacity-40 transition-colors whitespace-nowrap shrink-0"
            >
              <Square className="w-3.5 h-3.5" />
              <span>CANCEL_TASK</span>
            </button>
          </div>
        </div>

        {/* Live Stream + Blind Vault + Dynamic Tab */}
        <div className="xl:col-span-7 space-y-6">
          {/* Blind Vault Prompt if triggered */}
          {pendingVaultAlias && (
            <div className="border border-amber-300 dark:border-amber-700 rounded-lg bg-amber-50 dark:bg-amber-950/30 p-4 space-y-3">
              <div className="flex items-center gap-2 text-xs font-semibold text-amber-900 dark:text-amber-200">
                <KeyRound className="w-4 h-4" />
                <span>Inbound VAULT_SECRET_REQUEST · Alias: {pendingVaultAlias}</span>
              </div>
              <p className="text-xs text-amber-800 dark:text-amber-300">
                C++ Brain requested a blind Keystore lookup. Respond with VAULT_SECRET_RESPONSE without persisting the key to SQLite or LMDB.
              </p>
              <div className="flex flex-wrap items-center gap-2">
                <input
                  type="text"
                  value={vaultSecretInput}
                  onChange={(e) => setVaultSecretInput(e.target.value)}
                  className="flex-1 min-w-[200px] px-3 py-1.5 text-xs font-mono rounded border border-amber-300 dark:border-amber-700 bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100"
                />
                <button
                  type="button"
                  onClick={() => vaultResolveRef.current?.(true, vaultSecretInput)}
                  className="px-3 py-1.5 text-xs font-medium rounded bg-emerald-600 hover:bg-emerald-700 text-white whitespace-nowrap shrink-0"
                >
                  Grant Secret (found=true)
                </button>
                <button
                  type="button"
                  onClick={() => vaultResolveRef.current?.(false, '')}
                  className="px-3 py-1.5 text-xs font-medium rounded bg-rose-600 hover:bg-rose-700 text-white whitespace-nowrap shrink-0"
                >
                  Deny (found=false)
                </button>
              </div>
            </div>
          )}

          {/* Screen / Web Action Approval Prompt if triggered */}
          {pendingAction && (
            <div className="border border-sky-300 dark:border-sky-700 rounded-lg bg-sky-50 dark:bg-sky-950/30 p-4 space-y-3">
              <div className="flex items-center gap-2 text-xs font-semibold text-sky-900 dark:text-sky-200">
                <MousePointerClick className="w-4 h-4" />
                <span>Inbound ACTION_REQUEST · {pendingAction.actionType}</span>
              </div>
              <p className="text-xs text-sky-800 dark:text-sky-300 font-mono break-all">
                Target: {pendingAction.target}
                {pendingAction.textOrUrl ? ` · URL: ${pendingAction.textOrUrl}` : ''}
                {typeof pendingAction.x === 'number' && pendingAction.x >= 0
                  ? ` · Coords: (${pendingAction.x}, ${pendingAction.y})`
                  : ''}
              </p>
              <div className="flex flex-wrap items-center gap-2">
                <button
                  type="button"
                  onClick={() => actionResolveRef.current?.(true)}
                  className="px-3 py-1.5 text-xs font-medium rounded bg-emerald-600 hover:bg-emerald-700 text-white whitespace-nowrap shrink-0"
                >
                  Approve Tap / Web Action
                </button>
                <button
                  type="button"
                  onClick={() => actionResolveRef.current?.(false)}
                  className="px-3 py-1.5 text-xs font-medium rounded bg-rose-600 hover:bg-rose-700 text-white whitespace-nowrap shrink-0"
                >
                  Decline Action
                </button>
              </div>
            </div>
          )}

          {/* Brain Stream Output */}
          <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-3">
            <div className="flex flex-wrap items-center justify-between gap-2 border-b border-slate-200 dark:border-slate-800 pb-3">
              <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">Brain Execution Stream</h3>
              <span className="text-xs font-mono text-slate-500 dark:text-slate-400">{lifecycleState}</span>
            </div>
            <pre className="min-h-[160px] max-h-[260px] overflow-y-auto p-3.5 rounded-md bg-slate-950 text-slate-100 text-xs font-mono whitespace-pre-wrap leading-relaxed border border-slate-800">
              {streamedOutput || 'Waiting for INFER_REQUEST or PING over NDJSON socket...'}
            </pre>
          </div>

          {/* Dynamic Tab Schema Preview (when emitted by Brain) */}
          {dynamicTab && (
            <DynamicTabRenderer
              schema={dynamicTab}
              onTriggerAction={(pluginId, actionLabel) => {
                appendPacket('inbound', {
                  type: 'TASK_HEARTBEAT',
                  detail: `ctx.tab action "${actionLabel}" invoked on ${pluginId}`,
                });
              }}
            />
          )}

          {/* Raw NDJSON Packet Injector + Wire Inspector */}
          <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-3">
            <div className="flex flex-wrap items-center justify-between gap-3">
              <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">NDJSON Wire Inspector</h3>
              <div className="flex items-center gap-2">
                <div className="flex items-center gap-1 p-0.5 rounded-md bg-slate-100 dark:bg-slate-900 border border-slate-200 dark:border-slate-800">
                  {(['all', 'outbound', 'inbound'] as const).map((f) => (
                    <button
                      key={f}
                      type="button"
                      onClick={() => setLogFilter(f)}
                      className={`px-2.5 py-1 text-xs font-medium rounded capitalize transition-colors whitespace-nowrap shrink-0 ${
                        logFilter === f
                          ? 'bg-white dark:bg-slate-800 text-slate-900 dark:text-slate-100 shadow-sm'
                          : 'text-slate-500 dark:text-slate-400'
                      }`}
                    >
                      {f}
                    </button>
                  ))}
                </div>
                <button
                  type="button"
                  onClick={() => setPacketLogs([])}
                  className="p-1.5 rounded border border-slate-200 dark:border-slate-700 text-slate-500 hover:text-slate-800 dark:hover:text-slate-200"
                  title="Clear wire log"
                >
                  <Trash2 className="w-3.5 h-3.5" />
                </button>
              </div>
            </div>

            <div className="flex gap-2">
              <input
                type="text"
                value={customJsonDraft}
                onChange={(e) => setCustomJsonDraft(e.target.value)}
                placeholder='{"type":"PING"}'
                className="flex-1 px-3 py-1.5 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              />
              <button
                type="button"
                onClick={handleSendRawPacket}
                className="flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md bg-slate-900 dark:bg-slate-700 text-white hover:bg-slate-800 dark:hover:bg-slate-600 whitespace-nowrap shrink-0"
              >
                <Send className="w-3.5 h-3.5" />
                <span>Send Raw</span>
              </button>
            </div>

            <div className="max-h-[260px] overflow-y-auto divide-y divide-slate-100 dark:divide-slate-800 border border-slate-200 dark:border-slate-800 rounded-md">
              {filteredLogs.length === 0 ? (
                <div className="p-6 text-center text-xs text-slate-500 dark:text-slate-400">
                  No NDJSON frames recorded yet. Send PING or dispatch an INFER_REQUEST.
                </div>
              ) : (
                filteredLogs.map((log) => (
                  <div key={log.id} className="p-2.5 text-xs space-y-1 hover:bg-slate-50 dark:hover:bg-slate-900/50">
                    <div className="flex flex-wrap items-center justify-between gap-2">
                      <div className="flex items-center gap-2 font-mono">
                        <span
                          className={
                            log.direction === 'outbound'
                              ? 'text-sky-600 dark:text-sky-400 font-semibold'
                              : 'text-emerald-600 dark:text-emerald-400 font-semibold'
                          }
                        >
                          {log.direction === 'outbound' ? 'HARNESS → BRAIN' : 'BRAIN → HARNESS'}
                        </span>
                        <span className="text-slate-400">·</span>
                        <span className="font-semibold text-slate-900 dark:text-slate-100">{log.messageType}</span>
                      </div>
                      <div className="flex items-center gap-2 text-slate-500 dark:text-slate-400 font-mono tabular-nums">
                        <span className={log.valid ? 'text-emerald-600 dark:text-emerald-400' : 'text-rose-600 dark:text-rose-400'}>
                          {log.valid ? 'Valid' : log.validationNote}
                        </span>
                        <span>·</span>
                        <span>{log.timestamp}</span>
                      </div>
                    </div>
                    <pre className="text-[11px] font-mono text-slate-600 dark:text-slate-300 overflow-x-auto whitespace-pre-wrap break-all">
                      {log.rawJson}
                    </pre>
                  </div>
                ))
              )}
            </div>
          </div>
        </div>
      </div>
    </div>
  );
};
