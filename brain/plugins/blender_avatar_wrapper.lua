-- Cordis-style LuaJIT wrapper for Headless Blender CLI in Proot Kali
-- Handles .zip unpacking, VRM/Humanoid bone retargeting, and mesh ARMATURE_AUTO rigging.

local plugin = {
  name = "blender-avatar-rig",
  inject = { "proot", "tab" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "blender-avatar-rig",
  "title": "Blender Avatar Auto-Rigger",
  "layout": "form",
  "fields": [
    { "id": "avatarPath", "type": "text", "label": "Input VRM / GLB / ZIP", "value": "/storage/emulated/0/Download/vrm models/crimson_empress.glb" },
    { "id": "rigMode", "type": "select", "label": "Pipeline Pass", "value": "auto-detect", "options": ["auto-detect", "retarget-bones", "autorig-humanoid", "inspect-only"] },
    { "id": "outputGlb", "type": "text", "label": "Output Rigged GLB", "value": "/tmp/lilith_os/avatars/rigged_avatar.glb" },
    { "id": "runBlender", "type": "action", "label": "Run Headless Blender" }
  ]
}
]]

function plugin.apply(ctx)
  ctx.tab("Blender Avatar Auto-Rigger", TAB_SCHEMA)

  ctx.command("blender.autorig", function(input_path, out_glb)
    local out_target = (out_glb and out_glb ~= "") and out_glb or "/storage/emulated/0/Download/LilithOS/avatars/rigged_avatar.glb"
    local cmd = string.format(
      "blender --background --factory-startup --python /opt/lilith/scripts/blender_avatar_rig.py -- %q %q",
      input_path,
      out_target
    )
    local sock = io.popen(string.format("printf '%%s\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null", cmd))
    local out = sock and sock:read("*a") or ""
    if sock then sock:close() end
    if out ~= "" then
      return { ok = true, exitCode = 0, stdout = out }
    end

    local handle = io.popen("proot-distro login kali -- " .. cmd .. " 2>&1")
    if not handle then
      return { ok = false, stderr = "Proot Blender invocation failure" }
    end
    local stdout = handle:read("*a")
    local ok, _, code = handle:close()
    return { ok = ok == true, exitCode = code or 0, stdout = stdout }
  end)
end

return plugin
