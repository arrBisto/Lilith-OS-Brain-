-- Cordis-style LuaJIT wrapper for Godot 4 Headless CLI (linux.arm64) inside Proot Kali
-- Never compiled into the APK; executes inside Proot worker socket.

local plugin = {
  name = "godot-headless-cli",
  inject = { "proot", "tab" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "godot-headless-cli",
  "title": "Godot 4 Headless CLI",
  "layout": "form",
  "fields": [
    { "id": "projectDir", "type": "text", "label": "Godot Project Path", "value": "/workspace/godot_avatar_stage" },
    { "id": "cliPass", "type": "select", "label": "Headless Action", "value": "--check-only", "options": ["--check-only", "--doctool", "--export-pack", "--quit"] },
    { "id": "exportTarget", "type": "text", "label": "Output / Script Arg", "value": "/storage/emulated/0/Download/LilithOS/godot_build.pck" },
    { "id": "runGodot", "type": "action", "label": "Invoke Godot Headless" }
  ]
}
]]

local SAFE_FLAGS = {
  ["--check-only"] = "--check-only --quit",
  ["--quit"] = "--quit",
  ["--doctool"] = "--doctool /opt/lilith/rag/godot_xml --no-docbase --quit",
  ["--export-pack"] = "--export-pack Android",
}

function plugin.apply(ctx)
  ctx.tab("Godot 4 Headless CLI", TAB_SCHEMA)

  ctx.command("godot.run", function(project_dir, mode_flag)
    local default_proj = (ctx.workspace and ctx.workspace ~= "") and ctx.workspace or "/workspace/godot_avatar_stage"
    local proj = (project_dir and project_dir ~= "") and project_dir or default_proj
    local mapped = SAFE_FLAGS[mode_flag] or "--check-only --quit"
    local pck_out = proj .. "/godot_build.pck"
    local cmd
    if mode_flag == "--export-pack" then
      cmd = string.format("/opt/lilith/bin/godot --headless --path %q %s %q", proj, mapped, pck_out)
    elseif mode_flag == "--doctool" then
      cmd = "/opt/lilith/bin/godot --headless " .. mapped
    else
      cmd = string.format("/opt/lilith/bin/godot --headless --path %q %s", proj, mapped)
    end

    local sock = io.popen(string.format("printf '%%s\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null", cmd))
    local out = sock and sock:read("*a") or ""
    if sock then sock:close() end
    if out ~= "" then
      return { ok = true, exitCode = 0, stdout = out }
    end

    local handle = io.popen("proot-distro login kali -- " .. cmd .. " 2>&1")
    if not handle then
      return { ok = false, stderr = "Proot Godot invocation failure" }
    end
    local stdout = handle:read("*a")
    local ok, _, code = handle:close()
    return { ok = ok == true, exitCode = code or 0, stdout = stdout }
  end)
end

return plugin
