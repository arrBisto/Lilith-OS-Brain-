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
