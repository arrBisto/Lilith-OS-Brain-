-- Cordis-style LuaJIT wrapper for 100% Offline APK Compilation in Proot Kali (aarch64)
-- Supports Gradle (--offline) and zero-network direct AAPT2 -> javac/kotlinc -> d8 -> zipalign -> apksigner.

local plugin = {
  name = "offline-apk-builder",
  inject = { "proot", "tab" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "offline-apk-builder",
  "title": "Offline APK Builder",
  "layout": "form",
  "fields": [
    { "id": "projectDir", "type": "text", "label": "Android Project Root", "value": "/workspace/android_app" },
    { "id": "buildPipeline", "type": "select", "label": "Offline Pipeline", "value": "auto", "options": ["auto", "gradle-offline", "aapt2-direct"] },
    { "id": "outputApk", "type": "text", "label": "Signed APK Output", "value": "/storage/emulated/0/Download/LilithOS/apks/app_offline.apk" },
    { "id": "buildBtn", "type": "action", "label": "Compile APK Offline" }
  ]
}
]]

function plugin.apply(ctx)
  ctx.tab("Offline APK Builder", TAB_SCHEMA)

  ctx.command("apk.build", function(project_dir, build_mode)
    local proj = (project_dir and project_dir ~= "") and project_dir or ((ctx.workspace and ctx.workspace ~= "") and ctx.workspace or "/workspace/android_app")
    local mode = (build_mode and build_mode ~= "") and build_mode or "auto"
    local cmd = string.format("bash /opt/lilith/scripts/offline_apk_builder.sh %q %q", proj, mode)

    local sock = io.popen(string.format("printf '%%s\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null", cmd))
    local out = sock and sock:read("*a") or ""
    if sock then sock:close() end
    if out ~= "" then
      return { ok = true, exitCode = 0, stdout = out }
    end

    local handle = io.popen("proot-distro login kali -- " .. cmd .. " 2>&1")
    if not handle then
      return { ok = false, stderr = "Proot APK builder invocation failure" }
    end
    local stdout = handle:read("*a")
    local ok, _, code = handle:close()
    return { ok = ok == true, exitCode = code or 0, stdout = stdout }
  end)
end

return plugin
