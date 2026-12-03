-- Cordis-style LuaJIT wrapper for Craft Anything (https://github.com/storytold/craft-anything)
-- Executes pre-compiled linux-aarch64 release binary inside Proot Kali Linux.

local plugin = {
  name = "craft-anything-cli",
  inject = { "proot", "tab" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "craft-anything-cli",
  "title": "Craft Anything Synthesizer",
  "layout": "form",
  "fields": [
    { "id": "blueprintSpec", "type": "text", "label": "Target Specification", "value": "Generate minimal ARM64 seccomp BPF profile" },
    { "id": "verifyOutput", "type": "toggle", "label": "Run Semgrep QA Pass", "value": true },
    { "id": "maxTokens", "type": "slider", "label": "Synthesis Budget", "value": 2048, "min": 512, "max": 8192 },
    { "id": "craftBtn", "type": "action", "label": "Invoke Craft Anything" }
  ]
}
]]

function plugin.apply(ctx)
  ctx.tab("Craft Anything Synthesizer", TAB_SCHEMA)

  ctx.command("craft.run", function(spec, verify)
    local prefix = ""
    if ctx.workspace and ctx.workspace ~= "" then
      prefix = string.format("cd %q && ", ctx.workspace)
    end
    local cmd = prefix .. string.format(
      "/opt/lilith/bin/craft-anything --spec %q --format json",
      spec
    )
    local sock = io.popen(string.format("printf '%%s\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null", cmd))
    local out = sock and sock:read("*a") or ""
    if sock then sock:close() end
    if out ~= "" then
      return { ok = true, exitCode = 0, stdout = out, qaRequested = verify == true }
    end

    local handle = io.popen("proot-distro login kali -- " .. cmd .. " 2>&1")
    if not handle then
      return { ok = false, stderr = "Proot execution failure" }
    end
    local stdout = handle:read("*a")
    local ok, _, code = handle:close()
    return { ok = ok == true, exitCode = code or 0, stdout = stdout, qaRequested = verify == true }
  end)
end

return plugin
