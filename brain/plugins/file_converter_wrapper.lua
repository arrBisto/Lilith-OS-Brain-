-- Cordis-style Universal Offline File Converter
-- Tries native C++ (<20ms stb_image / dr_wav / miniz) first, then Proot file_convert.py.

local plugin = {
  name = "universal-file-converter",
  inject = { "proot", "tab" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "universal-file-converter",
  "title": "Universal File Converter",
  "layout": "form",
  "fields": [
    { "id": "sourcePath", "type": "text", "label": "Source File Path", "value": "/storage/emulated/0/Download/photo.jpg" },
    { "id": "targetPath", "type": "text", "label": "Target Path or Extension", "value": "/storage/emulated/0/Download/photo.png" },
    { "id": "convertBtn", "type": "action", "label": "Convert File Offline" }
  ]
}
]]

function plugin.apply(ctx)
  ctx.tab("Universal File Converter", TAB_SCHEMA)

  ctx.command("file.convert", function(src_path, dst_path)
    if ctx.maths and ctx.maths.convert then
      local ok_native, msg = ctx.maths.convert(src_path, dst_path)
      if ok_native then
        return { ok = true, exitCode = 0, stdout = msg }
      end
    end

    local cmd = string.format("python3 /opt/lilith/scripts/file_convert.py %q %q", src_path, dst_path)
    local sock = io.popen(string.format("printf '%%s\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null", cmd))
    local out = sock and sock:read("*a") or ""
    if sock then sock:close() end
    if out ~= "" then
      return { ok = true, exitCode = 0, stdout = out }
    end

    local handle = io.popen("proot-distro login kali -- " .. cmd .. " 2>&1")
    if not handle then
      return { ok = false, stderr = "Proot file_convert invocation failure" }
    end
    local stdout = handle:read("*a")
    local ok, _, code = handle:close()
    return { ok = ok == true, exitCode = code or 0, stdout = stdout }
  end)
end

return plugin
