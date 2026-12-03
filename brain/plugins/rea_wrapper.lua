-- Cordis-style LuaJIT wrapper for REA (https://github.com/morluto/rea)
-- Runs exclusively inside Proot Kali Linux; never compiled into C++/Kotlin APK.

local plugin = {
  name = "rea-reverse-engineer",
  inject = { "proot", "tab", "scratchpad" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "rea-reverse-engineer",
  "title": "REA Binary Inspector",
  "layout": "split",
  "fields": [
    { "id": "targetBinary", "type": "text", "label": "ELF / APK Artifact Path", "value": "/workspace/samples/libtarget.so" },
    { "id": "passMode", "type": "select", "label": "Analysis Pass", "value": "cfg-decompile", "options": ["symbols", "cfg-decompile", "strings-xref", "patch-diff"] },
    { "id": "deepXref", "type": "toggle", "label": "Cross-Reference Callgraph", "value": true },
    { "id": "runBtn", "type": "action", "label": "Run REA in Proot" }
  ]
}
]]

local function exec_via_worker_or_proot(cmd)
  local sock_cmd = string.format(
    "printf '%%s\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null",
    cmd
  )
  local handle = io.popen(sock_cmd)
  local output = handle and handle:read("*a") or ""
  if handle then handle:close() end
  if output ~= "" then
    return { ok = true, exitCode = 0, stdout = output }
  end

  local fallback = io.popen("proot-distro login kali -- " .. cmd .. " 2>&1")
  if not fallback then
    return { ok = false, stderr = "Failed to spawn Proot Kali shell" }
  end
  local fb_out = fallback:read("*a")
  local ok, _, code = fallback:close()
  return { ok = ok == true, exitCode = code or 0, stdout = fb_out }
end

function plugin.apply(ctx)
  ctx.tab("REA Binary Inspector", TAB_SCHEMA)

  ctx.command("rea.analyze", function(target_path, pass_mode)
    local prefix = ""
    if ctx.workspace and ctx.workspace ~= "" then
      prefix = string.format("cd %q && ", ctx.workspace)
    end
    local cmd = prefix .. string.format(
      "node /opt/lilith/rea/dist/cli.js --target %q --pass %q --json",
      target_path,
      pass_mode or "cfg-decompile"
    )
    return exec_via_worker_or_proot(cmd)
  end)
end

return plugin
