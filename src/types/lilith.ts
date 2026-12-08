export type AppSection =
  | 'architecture'
  | 'uds-harness'
  | 'scaffold'
  | 'memory'
  | 'plugins'
  | 'labs';

export type InferMode = 'Standard' | 'REA' | 'Craft';
export type ReasoningMode = 'Fast' | 'Deep Think' | 'Agentic';
export type SwarmMode = 'Relay' | 'Parallel' | 'Hybrid' | 'Failover';

export interface ActiveSkill {
  name: string;
  triggerCommand: string;
  category: string;
}

export interface GotchaEntry {
  id: number;
  title: string;
  errorSignature: string;
  rootCause: string;
  mitigationRule: string;
  severity: 'LOW' | 'MEDIUM' | 'HIGH' | 'CRITICAL';
  hits: number;
}

export interface AttachmentItem {
  displayName: string;
  isImage: boolean;
  sizeBytes: number;
  textSnippet: string;
}

export type HarnessTab = 'avatar_chat' | 'agent_chat' | 'coding' | 'projects' | 'build';

export interface InferRequestPayload {
  type: 'INFER_REQUEST';
  requestId: string;
  prompt: string;
  mode: InferMode;
  reasoningMode: ReasoningMode;
  modelId: string;
  swarmMode: SwarmMode;
  harnessTab?: HarnessTab;
  soulPreset?: string;
  witMode?: string;
  activeProjectName?: string;
  workspaceRoot?: string;
  soulBanterEnabled: boolean;
  lilithNsfw?: boolean;
  unrestrictedMode?: boolean;
  thermalThrottled: boolean;
  allowDeviceActions: boolean;
  loopBreakerMaxAttempts: number;
  ttsSpeakerId?: number;
  voiceGender?: string;
  activeBotName: string;
  activeBotPrompt: string;
  activeDirectives: string[];
  activeSkills: ActiveSkill[];
  ragSnippets: string[];
  gotchas: Array<{
    id: number;
    title: string;
    errorSignature: string;
    mitigationRule: string;
  }>;
  attachments: AttachmentItem[];
  scratchpad: string;
}

export type OutboundMessage =
  | { type: 'PING' }
  | InferRequestPayload
  | {
      type: 'VAULT_SECRET_RESPONSE';
      requestId: string;
      alias: string;
      secret: string;
      found: boolean;
    }
  | {
      type: 'ACTION_RESPONSE';
      requestId: string;
      actionId: string;
      actionType: 'screen_dump' | 'screen_tap' | 'web_click' | 'web_fetch';
      approved: boolean;
      ok: boolean;
      observation: string;
      screenshotPath?: string;
    }
  | { type: 'HARNESS_ACTIVITY'; building: boolean; taskLabel?: string; charging?: boolean }
  | { type: 'VOICE_PREWARM'; botName: string; modelId?: string; thermalThrottled?: boolean }
  | { type: 'VOICE_BARGE_IN'; requestId?: string }
  | { type: 'LIST_SKILLS'; filter?: string }
  | { type: 'CANCEL_TASK'; requestId: string };

export type InboundMessage =
  | { type: 'PONG'; engine: string; version: string }
  | { type: 'TASK_STARTED'; detail: string }
  | { type: 'TASK_HEARTBEAT'; detail: string }
  | { type: 'TOKEN_DELTA'; delta: string }
  | {
      type: 'TTS_AUDIO_FRAME';
      requestId: string;
      wavPath: string;
      sampleRate: number;
      prePauseMs: number;
      pitchScale: number;
      timeRatio: number;
      stinger: string;
      emotionTag: string;
      text: string;
    }
  | { type: 'VAULT_SECRET_REQUEST'; alias: string }
  | {
      type: 'ACTION_REQUEST';
      requestId: string;
      actionId: string;
      actionType: 'screen_dump' | 'screen_tap' | 'web_click' | 'web_fetch';
      target: string;
      textOrUrl?: string;
      x?: number;
      y?: number;
    }
  | { type: 'DYNAMIC_TAB_SCHEMA'; title: string; schemaJson: string }
  | {
      type: 'IMAGE_GENERATED';
      requestId: string;
      modelPath: string;
      imagePath: string;
      width: number;
      height: number;
      prompt: string;
    }
  | { type: 'SCRATCHPAD_UPDATE'; text: string }
  | {
      type: 'GOTCHA_RECORD';
      title: string;
      errorSignature: string;
      rootCause: string;
      mitigationRule: string;
      severity: 'LOW' | 'MEDIUM' | 'HIGH' | 'CRITICAL';
    }
  | { type: 'WORKSPACE_WRITE'; path: string; content: string }
  | { type: 'WORKSPACE_REFRESH' }
  | {
      type: 'SKILLS_CATALOG';
      repo: string;
      installDir: string;
      installedCount: number;
      totalCount: number;
      skills: Array<ActiveSkill & { installed: boolean; description: string; scriptCount?: number }>;
    }
  | { type: 'TASK_COMPLETED'; detail: string }
  | { type: 'TASK_FAILED'; error: string };

export interface UdsPacketLog {
  id: string;
  timestamp: string;
  direction: 'outbound' | 'inbound';
  messageType: string;
  rawJson: string;
  valid: boolean;
  validationNote?: string;
}

export interface DynamicTabField {
  id: string;
  type: 'text' | 'select' | 'toggle' | 'slider' | 'code' | 'action' | 'metric';
  label: string;
  value?: string | number | boolean;
  options?: string[];
  min?: number;
  max?: number;
  description?: string;
}

export interface DynamicTabSchema {
  pluginId: string;
  title: string;
  layout: 'form' | 'split' | 'telemetry';
  fields: DynamicTabField[];
}

export interface SubsystemSpec {
  id: string;
  index: string;
  title: string;
  layer: 'Core Runtime' | 'Memory & Knowledge' | 'Plugins & Sandbox' | 'Cognition & Swarm';
  summary: string;
  components: string[];
  constraints: string[];
  targetSection: AppSection;
}

export interface LockedLibrary {
  name: string;
  acquisition: 'Build-Time' | 'Setup Wizard';
  role: string;
  subsystem: string;
  license: string;
}

export interface RagSnippet {
  id: string;
  domain: 'Core Engine' | 'Game Physics' | 'Astrophysics' | 'Calculus' | 'Security QA' | 'Blender & Godot CLI';
  source: string;
  score: number;
  text: string;
}

export interface ScaffoldFile {
  path: string;
  language: 'cpp' | 'cmake' | 'lua' | 'bash' | 'json' | 'python';
  subsystem: string;
  summary: string;
  content: string;
}
