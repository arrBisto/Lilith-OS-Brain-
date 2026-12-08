import { InboundMessage, OutboundMessage } from '../types/lilith';

export interface ValidationResult {
  valid: boolean;
  note: string;
}

const VALID_OUTBOUND_TYPES = new Set([
  'PING',
  'INFER_REQUEST',
  'VAULT_SECRET_RESPONSE',
  'ACTION_RESPONSE',
  'HARNESS_ACTIVITY',
  'VOICE_PREWARM',
  'VOICE_BARGE_IN',
  'LIST_SKILLS',
  'CANCEL_TASK',
]);

const VALID_INBOUND_TYPES = new Set([
  'PONG',
  'TASK_STARTED',
  'TASK_HEARTBEAT',
  'TOKEN_DELTA',
  'TTS_AUDIO_FRAME',
  'VAULT_SECRET_REQUEST',
  'ACTION_REQUEST',
  'DYNAMIC_TAB_SCHEMA',
  'IMAGE_GENERATED',
  'SCRATCHPAD_UPDATE',
  'GOTCHA_RECORD',
  'WORKSPACE_WRITE',
  'WORKSPACE_REFRESH',
  'SKILLS_CATALOG',
  'TASK_COMPLETED',
  'TASK_FAILED',
]);

export function validateNdjsonPacket(
  rawLine: string,
  direction: 'outbound' | 'inbound'
): ValidationResult {
  try {
    const parsed = JSON.parse(rawLine) as Record<string, unknown>;
    if (!parsed || typeof parsed !== 'object' || typeof parsed.type !== 'string') {
      return { valid: false, note: 'Missing string "type" field' };
    }
    const allowed = direction === 'outbound' ? VALID_OUTBOUND_TYPES : VALID_INBOUND_TYPES;
    if (!allowed.has(parsed.type)) {
      return { valid: false, note: `Unknown ${direction} type "${parsed.type}"` };
    }

    if (parsed.type === 'INFER_REQUEST') {
      const required = ['requestId', 'prompt', 'mode', 'reasoningMode', 'swarmMode'];
      for (const key of required) {
        if (typeof parsed[key] !== 'string' || !(parsed[key] as string).length) {
          return { valid: false, note: `INFER_REQUEST missing "${key}"` };
        }
      }
      if (!['Standard', 'REA', 'Craft'].includes(parsed.mode as string)) {
        return { valid: false, note: 'mode must be Standard | REA | Craft' };
      }
      if (!['Fast', 'Deep Think', 'Agentic'].includes(parsed.reasoningMode as string)) {
        return { valid: false, note: 'reasoningMode must be Fast | Deep Think | Agentic' };
      }
      if (!['Relay', 'Parallel', 'Hybrid', 'Failover'].includes(parsed.swarmMode as string)) {
        return { valid: false, note: 'swarmMode must be Relay | Parallel | Hybrid | Failover' };
      }
      if (parsed.lilithNsfw !== undefined && typeof parsed.lilithNsfw !== 'boolean') {
        return { valid: false, note: 'lilithNsfw must be boolean when provided' };
      }
      if (parsed.unrestrictedMode !== undefined && typeof parsed.unrestrictedMode !== 'boolean') {
        return { valid: false, note: 'unrestrictedMode must be boolean when provided' };
      }
      if (parsed.voiceGender !== undefined && typeof parsed.voiceGender !== 'string') {
        return { valid: false, note: 'voiceGender must be string when provided' };
      }
      if (parsed.ttsSpeakerId !== undefined && typeof parsed.ttsSpeakerId !== 'number') {
        return { valid: false, note: 'ttsSpeakerId must be number when provided' };
      }
    }

    if (parsed.type === 'VAULT_SECRET_RESPONSE') {
      if (typeof parsed.alias !== 'string' || typeof parsed.found !== 'boolean') {
        return { valid: false, note: 'VAULT_SECRET_RESPONSE requires alias and boolean found' };
      }
    }

    if (parsed.type === 'ACTION_REQUEST') {
      if (typeof parsed.actionId !== 'string' || typeof parsed.actionType !== 'string') {
        return { valid: false, note: 'ACTION_REQUEST requires actionId and actionType' };
      }
    }

    if (parsed.type === 'ACTION_RESPONSE') {
      if (typeof parsed.actionId !== 'string' || typeof parsed.approved !== 'boolean') {
        return { valid: false, note: 'ACTION_RESPONSE requires actionId and boolean approved' };
      }
    }

    if (parsed.type === 'HARNESS_ACTIVITY') {
      if (typeof parsed.building !== 'boolean') {
        return { valid: false, note: 'HARNESS_ACTIVITY requires boolean building flag' };
      }
    }

    if (parsed.type === 'VOICE_PREWARM') {
      if (typeof parsed.botName !== 'string' || !parsed.botName.length) {
        return { valid: false, note: 'VOICE_PREWARM requires botName' };
      }
    }

    if (parsed.type === 'TTS_AUDIO_FRAME') {
      if (typeof parsed.wavPath !== 'string' || typeof parsed.sampleRate !== 'number') {
        return { valid: false, note: 'TTS_AUDIO_FRAME requires wavPath and numeric sampleRate' };
      }
    }

    if (parsed.type === 'GOTCHA_RECORD') {
      if (typeof parsed.errorSignature !== 'string' || typeof parsed.mitigationRule !== 'string') {
        return { valid: false, note: 'GOTCHA_RECORD requires errorSignature and mitigationRule' };
      }
    }

    if (parsed.type === 'IMAGE_GENERATED') {
      if (typeof parsed.imagePath !== 'string' || typeof parsed.modelPath !== 'string') {
        return { valid: false, note: 'IMAGE_GENERATED requires imagePath and modelPath' };
      }
    }

    if (parsed.type === 'WORKSPACE_WRITE') {
      if (typeof parsed.path !== 'string' || !parsed.path.length || typeof parsed.content !== 'string') {
        return { valid: false, note: 'WORKSPACE_WRITE requires non-empty path and string content' };
      }
      if (parsed.path.endsWith('.lilith_project.json')) {
        return { valid: false, note: 'WORKSPACE_WRITE must not overwrite .lilith_project.json' };
      }
    }

    return { valid: true, note: 'Contract verified (UTF-8 NDJSON)' };
  } catch (err) {
    return { valid: false, note: err instanceof Error ? err.message : 'Invalid JSON' };
  }
}

export function serializePacket(msg: OutboundMessage | InboundMessage): string {
  return JSON.stringify(msg);
}
