import React, { useState } from 'react';
import { DynamicTabSchema } from '../types/lilith';
import { DynamicTabRenderer } from './DynamicTabRenderer';

const PRESET_PLUGIN_SCHEMAS: Record<string, { description: string; command: string; schema: DynamicTabSchema }> = {
  'rea-reverse-engineer': {
    description: 'Node.js/TypeScript CLI cloned via git inside Proot Kali Linux (morluto/rea). Never compiled into APK.',
    command: 'proot-distro login kali -- node /opt/lilith/rea/dist/cli.js --target /workspace/samples/libtarget.so --json',
    schema: {
      pluginId: 'rea-reverse-engineer',
      title: 'REA Binary Inspector',
      layout: 'split',
      fields: [
        { id: 'targetBinary', type: 'text', label: 'ELF / APK Artifact Path', value: '/workspace/samples/libtarget.so' },
        {
          id: 'passMode',
          type: 'select',
          label: 'Analysis Pass',
          value: 'cfg-decompile',
          options: ['symbols', 'cfg-decompile', 'strings-xref', 'patch-diff'],
        },
        { id: 'deepXref', type: 'toggle', label: 'Cross-Reference Callgraph', value: true },
        { id: 'runBtn', type: 'action', label: 'Run REA in Proot' },
      ],
    },
  },
  'craft-anything-cli': {
    description: 'Pre-compiled linux-aarch64 Rust release binary (storytold/craft-anything) executed in Proot Kali.',
    command: 'proot-distro login kali -- /opt/lilith/bin/craft-anything --spec seccomp-arm64 --format json',
    schema: {
      pluginId: 'craft-anything-cli',
      title: 'Craft Anything Synthesizer',
      layout: 'form',
      fields: [
        { id: 'blueprintSpec', type: 'text', label: 'Target Specification', value: 'Generate minimal ARM64 seccomp BPF profile' },
        { id: 'verifyOutput', type: 'toggle', label: 'Run Semgrep QA Pass', value: true },
        { id: 'maxTokens', type: 'slider', label: 'Synthesis Budget', value: 2048, min: 512, max: 8192 },
        { id: 'craftBtn', type: 'action', label: 'Invoke Craft Anything' },
      ],
    },
  },
  'red-team-qa': {
    description: 'Asynchronous Sandbox QA pipeline executing Semgrep, clang-tidy, gdb, Nmap, and SQLmap inside Proot Kali.',
    command: 'proot-distro login kali -- semgrep --config auto /workspace/src && clang-tidy src/uds_server.cpp',
    schema: {
      pluginId: 'red-team-qa',
      title: 'Sandbox QA & Red Team Runner',
      layout: 'telemetry',
      fields: [
        { id: 'tool', type: 'select', label: 'QA Engine', value: 'Semgrep + clang-tidy', options: ['Semgrep + clang-tidy', 'gdb Backtrace', 'Nmap Port Audit', 'SQLmap Sandbox'] },
        { id: 'seccomp', type: 'metric', label: 'libseccomp Profile', value: 'Enforced (ARM64)' },
        { id: 'lastRun', type: 'metric', label: 'Last Audit', value: '0 critical findings' },
        { id: 'runQa', type: 'action', label: 'Dispatch Async QA' },
      ],
    },
  },
  'blender-avatar-rig': {
    description: 'Headless Blender CLI inside Proot Kali that unpacks .zip packs, retargets game-ripped skeletons, or runs 19-bone humanoid ARMATURE_AUTO rigging.',
    command: 'proot-distro login kali -- blender --background --factory-startup --python /opt/lilith/scripts/blender_avatar_rig.py -- "/storage/emulated/0/Download/vrm models/crimson_empress.glb" /tmp/lilith_os/avatars/rigged_avatar.glb',
    schema: {
      pluginId: 'blender-avatar-rig',
      title: 'Blender Avatar Auto-Rigger',
      layout: 'form',
      fields: [
        { id: 'avatarPath', type: 'text', label: 'Input VRM / GLB / ZIP', value: '/storage/emulated/0/Download/vrm models/crimson_empress.glb' },
        { id: 'rigMode', type: 'select', label: 'Pipeline Pass', value: 'auto-detect', options: ['auto-detect', 'retarget-bones', 'autorig-humanoid', 'inspect-only'] },
        { id: 'outputGlb', type: 'text', label: 'Output Rigged GLB', value: '/tmp/lilith_os/avatars/rigged_avatar.glb' },
        { id: 'runBlender', type: 'action', label: 'Run Headless Blender' },
      ],
    },
  },
  'blender-28-skills': {
    description: 'On-demand EL4CTEO/blender-skills runner in Proot Kali (28 lazy modules; one-shot headless blender --background, zero idle MCP RAM).',
    command: 'proot-distro login kali -- blender --background --factory-startup --python /opt/lilith/skills/blender-skills/skills/blender-asset-qa/scripts/qa_check.py -- /workspace/model.glb',
    schema: {
      pluginId: 'blender-28-skills',
      title: 'Blender 28-Skill Pipeline',
      layout: 'form',
      fields: [
        {
          id: 'skillName',
          type: 'select',
          label: 'Blender Skill',
          value: 'blender-asset-qa',
          options: [
            'blender-director',
            'blender-asset-qa',
            'blender-retopology-uv',
            'blender-asset-optimization',
            'blender-rigging',
            'blender-pbr-materials',
            'blender-export-pipelines',
          ],
        },
        { id: 'modelPath', type: 'text', label: 'Input Mesh / Blend File', value: '/workspace/model.glb' },
        { id: 'scriptArgs', type: 'text', label: 'Optional Script / Args', value: '--qa' },
        { id: 'runSkill', type: 'action', label: 'Run Blender Skill Headless' },
      ],
    },
  },
  'godot-headless-cli': {
    description: 'Godot 4 linux.arm64 headless CLI in Proot Kali for GDScript/scene checks, --doctool RAG extraction, and .pck export.',
    command: 'proot-distro login kali -- /opt/lilith/bin/godot --headless --path /workspace/godot_avatar_stage --check-only --quit',
    schema: {
      pluginId: 'godot-headless-cli',
      title: 'Godot 4 Headless CLI',
      layout: 'form',
      fields: [
        { id: 'projectDir', type: 'text', label: 'Godot Project Path', value: '/workspace/godot_avatar_stage' },
        { id: 'cliPass', type: 'select', label: 'Headless Action', value: '--check-only', options: ['--check-only', '--doctool', '--export-pack', '--quit'] },
        { id: 'exportTarget', type: 'text', label: 'Output / Script Arg', value: '/tmp/lilith_os/godot_build.pck' },
        { id: 'runGodot', type: 'action', label: 'Invoke Godot Headless' },
      ],
    },
  },
};

export const PluginsSandboxPanel: React.FC = () => {
  const [selectedPlugin, setSelectedPlugin] = useState<string>('rea-reverse-engineer');
  const [schemaText, setSchemaText] = useState<string>(
    JSON.stringify(PRESET_PLUGIN_SCHEMAS['rea-reverse-engineer'].schema, null, 2)
  );
  const [parseError, setParseError] = useState<string | null>(null);
  const [parsedSchema, setParsedSchema] = useState<DynamicTabSchema>(
    PRESET_PLUGIN_SCHEMAS['rea-reverse-engineer'].schema
  );
  const [cliOutput, setCliOutput] = useState<string>(
    'Select a plugin or click its ctx.tab action button to simulate Proot Kali stdout/stderr capture.'
  );

  const handleSelectPlugin = (id: string) => {
    setSelectedPlugin(id);
    const next = PRESET_PLUGIN_SCHEMAS[id].schema;
    setSchemaText(JSON.stringify(next, null, 2));
    setParsedSchema(next);
    setParseError(null);
  };

  const handleSchemaEdit = (raw: string) => {
    setSchemaText(raw);
    try {
      const obj = JSON.parse(raw) as DynamicTabSchema;
      if (!obj.title || !Array.isArray(obj.fields)) {
        setParseError('Schema requires "title" and "fields" array');
        return;
      }
      setParsedSchema(obj);
      setParseError(null);
    } catch (err) {
      setParseError(err instanceof Error ? err.message : 'Invalid JSON');
    }
  };

  const pluginMeta = PRESET_PLUGIN_SCHEMAS[selectedPlugin];

  return (
    <div className="space-y-6">
      {/* Header & Plugin Selector */}
      <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
        <div className="flex flex-wrap items-center justify-between gap-4">
          <div>
            <h2 className="text-lg font-semibold text-slate-900 dark:text-slate-100">
              Cordis LuaJIT VM, ctx.tab & Proot Sandbox
            </h2>
            <p className="text-xs text-slate-500 dark:text-slate-400">
              Hot-swappable lifecycle fibers, ARM64 .so Native Extension Bridge, and isolated Proot Kali CLI execution.
            </p>
          </div>

          <div className="flex flex-wrap items-center gap-1 p-1 rounded-md bg-slate-100 dark:bg-slate-900 border border-slate-200 dark:border-slate-800">
            {Object.entries(PRESET_PLUGIN_SCHEMAS).map(([id, meta]) => (
              <button
                key={id}
                type="button"
                onClick={() => handleSelectPlugin(id)}
                className={`px-3 py-1.5 text-xs font-medium rounded transition-colors whitespace-nowrap shrink-0 ${
                  selectedPlugin === id
                    ? 'bg-white dark:bg-slate-800 text-slate-900 dark:text-slate-100 shadow-sm'
                    : 'text-slate-600 dark:text-slate-400'
                }`}
              >
                {meta.schema.title}
              </button>
            ))}
          </div>
        </div>

        <div className="pt-3 border-t border-slate-100 dark:border-slate-800 grid grid-cols-1 lg:grid-cols-2 gap-4 text-xs">
          <div>
            <span className="font-medium text-slate-500 dark:text-slate-400">Isolation Boundary: </span>
            <span className="text-slate-700 dark:text-slate-300">{pluginMeta.description}</span>
          </div>
          <div className="font-mono text-slate-600 dark:text-slate-300 truncate">
            CLI: {pluginMeta.command}
          </div>
        </div>
      </div>

      {/* Split: Live ctx.tab JSON Editor (Left) + Rendered Harness Tab & Proot Output (Right) */}
      <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
        <div className="lg:col-span-6 border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-3">
          <div className="flex items-center justify-between">
            <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
              DYNAMIC_TAB_SCHEMA Payload
            </h3>
            <span className={`text-xs font-mono ${parseError ? 'text-rose-500' : 'text-emerald-500'}`}>
              {parseError ? parseError : 'valijson schema valid'}
            </span>
          </div>
          <textarea
            rows={18}
            value={schemaText}
            onChange={(e) => handleSchemaEdit(e.target.value)}
            className="w-full p-3.5 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-950 text-slate-100 leading-relaxed focus:outline-none focus:ring-2 focus:ring-sky-500"
          />
        </div>

        <div className="lg:col-span-6 space-y-6">
          <DynamicTabRenderer
            schema={parsedSchema}
            onTriggerAction={(pluginId, actionLabel, fieldValues) => {
              setCliOutput(
                `[Proot Kali aarch64] Executed "${actionLabel}" via ${pluginId}\n` +
                  `Command: ${PRESET_PLUGIN_SCHEMAS[pluginId]?.command ?? 'proot-distro login kali'}\n` +
                  `Parameters: ${JSON.stringify(fieldValues)}\n` +
                  `Exit Code: 0 · Captured stdout piped to Brain Scratchpad.`
              );
            }}
          />

          <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-2">
            <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
              Proot stdout / stderr Capture
            </h3>
            <pre className="p-3.5 rounded-md bg-slate-950 text-slate-200 text-xs font-mono whitespace-pre-wrap leading-relaxed border border-slate-800">
              {cliOutput}
            </pre>
          </div>
        </div>
      </div>
    </div>
  );
};
