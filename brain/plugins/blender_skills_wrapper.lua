-- Cordis-style LuaJIT wrapper for EL4CTEO/blender-skills (28 lazy skills in Proot Kali)
-- Runs headless one-shot commands only when triggered (skips live MCP daemon to protect Android LMK RAM).

local plugin = {
  name = "blender-28-skills",
  inject = { "proot", "tab" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "blender-28-skills",
  "title": "Blender 28-Skill Pipeline",
  "layout": "form",
  "fields": [
    { "id": "skillName", "type": "select", "label": "Blender Skill", "value": "blender-asset-qa", "options": ["blender-director", "blender-asset-qa", "blender-retopology-uv", "blender-asset-optimization", "blender-rigging", "blender-pbr-materials", "blender-hardsurface-modeling", "blender-geometry-nodes", "blender-export-pipelines", "blender-pipeline-automation", "blender-rendering", "blender-animation"] },
    { "id": "modelPath", "type": "text", "label": "Input Mesh / Blend File", "value": "/workspace/model.glb" },
    { "id": "scriptArgs", "type": "text", "label": "Optional Script / Args", "value": "--qa" },
    { "id": "runSkill", "type": "action", "label": "Run Blender Skill Headless" }
  ]
}
]]

function plugin.apply(ctx)
  ctx.tab("Blender 28-Skill Pipeline", TAB_SCHEMA)

  ctx.command("blender.skill", function(skill_name, input_path, script_args)
    local slug = (skill_name and skill_name ~= "") and skill_name or "blender-asset-qa"
    local src = (input_path and input_path ~= "") and input_path or "/workspace/model.glb"
    local extra = (script_args and script_args ~= "") and script_args or ""
    local skill_dir = "/opt/lilith/skills/blender-skills/skills/" .. slug
    local cmd = string.format(
      'SKILL_DIR=%q; IN=%q; EXTRA=%q; ' ..
      'if [ ! -d "$SKILL_DIR" ]; then echo "ERR: Skill %s not installed. Run Setup Wizard online once."; exit 1; fi; ' ..
      'PY_SCRIPT="$(find "$SKILL_DIR/scripts" -maxdepth 2 -name \'*.py\' 2>/dev/null | head -n 1)"; ' ..
      'if [ -n "$PY_SCRIPT" ]; then blender --background --factory-startup --python "$PY_SCRIPT" -- "$IN" $EXTRA 2>&1; ' ..
      'else head -n 60 "$SKILL_DIR/SKILL.md"; fi',
      skill_dir, src, extra, slug
    )

    local sock = io.popen(string.format("printf '%%s\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null", cmd))
    local out = sock and sock:read("*a") or ""
    if sock then sock:close() end
    if out ~= "" then
      return { ok = true, exitCode = 0, stdout = out }
    end

    local handle = io.popen("proot-distro login kali -- bash -lc " .. string.format("%q", cmd) .. " 2>&1")
    if not handle then
      return { ok = false, stderr = "Proot blender-skills invocation failure" }
    end
    local stdout = handle:read("*a")
    local ok, _, code = handle:close()
    return { ok = ok == true, exitCode = code or 0, stdout = stdout }
  end)
end

return plugin
