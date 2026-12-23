#!/usr/bin/env lua
-- Standalone Rofi application category engine (Lua 5.4 + luafilesystem).
-- Single source of truth for categories, labels, optional icons, overrides,
-- mode symlink syncing, NixOS-aware caching, and desktop entry launching.
--
-- Usage:
--   rofi-apps-cat.lua --modes                 Sync mode symlinks and print Rofi args
--   rofi-apps-cat.lua --dry-run-exec <path>   Print parsed launch command (for testing)
--   cat-<id>                                  Invoked by Rofi script mode via symlink

local lfs = require("lfs")

-- ===================== User Configuration =====================
local CONFIG = {
  terminal = "kitty",
  -- Set to false to place each app in only its first matching category.
  multi_category = true,
  -- Leave icon = "" to display plain text with no placeholder or leading space.
  -- Fill icon (e.g. "󰨞") whenever you want an icon prefix before the label.
  drun = { label = "All", icon = "" },
  categories = {
    { id = "dev",    label = "Dev",    icon = "", match = { Development = true } },
    { id = "net",    label = "Net",    icon = "", match = { Network = true } },
    { id = "office", label = "Office", icon = "", match = { Office = true } },
    { id = "media",  label = "Media",  icon = "", match = { AudioVideo = true, Audio = true, Video = true, Graphics = true } },
    { id = "tools",  label = "Tools",  icon = "", match = { Utility = true } },
    { id = "sys",    label = "System", icon = "", match = { System = true, Settings = true } },
    { id = "other",  label = "Other",  icon = "", fallback = true },
  },
  -- Exact .desktop filename overrides (takes precedence over Categories=)
  overrides = {
    ["CC Switch.desktop"]           = "tools",
    ["rofi.desktop"]                = "sys",
    ["rofi-theme-selector.desktop"] = "sys",
  },
}
-- ==============================================================

local HOME = os.getenv("HOME") or ""
local CACHE_DIR = (os.getenv("XDG_CACHE_HOME") or (HOME .. "/.cache")) .. "/rofi-apps-cat"
local MODES_DIR = CACHE_DIR .. "/modes"
local CACHE_FILE = CACHE_DIR .. "/index.lua"

local function format_label(entry)
  if entry.icon and entry.icon ~= "" then
    return entry.icon .. " " .. entry.label
  end
  return entry.label
end

local function sanitize_field(s)
  if not s or s == "" then
    return ""
  end
  return (s:gsub("[%z\x1f\r\n]+", " "))
end

local function ensure_dir(path)
  local acc = ""
  if path:sub(1, 1) == "/" then
    acc = "/"
  end
  for part in path:gmatch("[^/]+") do
    acc = (acc == "/" or acc == "") and (acc .. part) or (acc .. "/" .. part)
    if not lfs.attributes(acc, "mode") then
      lfs.mkdir(acc)
    end
  end
end

local function abspath(p)
  if p:sub(1, 1) == "/" then
    return p
  end
  local cwd = lfs.currentdir() or "."
  return cwd .. "/" .. p
end

local function resolve_symlink_chain(path)
  local cur = path
  for _ = 1, 8 do
    local target = lfs.symlinkattributes(cur, "target")
    if not target then
      break
    end
    if target:sub(1, 1) == "/" then
      cur = target
    else
      local dir = cur:match("^(.*)/[^/]+$") or "."
      cur = dir .. "/" .. target
    end
  end
  return cur
end

local function stat_stamp(path)
  local resolved = resolve_symlink_chain(path)
  local st = lfs.attributes(resolved)
  if not st then
    return resolved .. ":missing"
  end
  return string.format(
    "%s:%s:%s:%s:%s",
    resolved,
    tostring(st.dev or 0),
    tostring(st.ino or 0),
    tostring(st.modification or 0),
    tostring(st.size or 0)
  )
end

local function get_application_dirs()
  local raw = {}
  local data_home = os.getenv("XDG_DATA_HOME")
  if not data_home or data_home == "" then
    data_home = HOME .. "/.local/share"
  end
  raw[#raw + 1] = data_home

  local data_dirs = os.getenv("XDG_DATA_DIRS")
  if not data_dirs or data_dirs == "" then
    data_dirs = "/usr/local/share:/usr/share"
  end
  for dir in data_dirs:gmatch("[^:]+") do
    if dir ~= "" then
      raw[#raw + 1] = dir
    end
  end

  local dirs = {}
  local seen = {}
  for _, base in ipairs(raw) do
    local app_dir = base:gsub("/+$", "") .. "/applications"
    local st = lfs.attributes(app_dir)
    if st and st.mode == "directory" then
      local key = tostring(st.dev or 0) .. ":" .. tostring(st.ino or 0)
      if not seen[key] then
        seen[key] = true
        dirs[#dirs + 1] = app_dir
      end
    end
  end
  return dirs
end

local function build_path_dirs()
  local dirs = {}
  local path_env = os.getenv("PATH") or ""
  for d in path_env:gmatch("[^:]+") do
    if d ~= "" then
      dirs[#dirs + 1] = d
    end
  end
  return dirs
end

local function is_executable(bin, path_dirs)
  if not bin or bin == "" then
    return true
  end
  if bin:find("/", 1, true) then
    return lfs.attributes(bin, "mode") == "file"
  end
  for _, d in ipairs(path_dirs) do
    if lfs.attributes(d .. "/" .. bin, "mode") == "file" then
      return true
    end
  end
  return false
end

local function parse_desktop_file(filepath)
  local f = io.open(filepath, "r")
  if not f then
    return nil
  end
  local in_de = false
  local entry = {}
  for line in f:lines() do
    local len = #line
    if len > 0 and line:byte(len) == 13 then
      line = line:sub(1, len - 1)
    end
    local c1 = line:byte(1)
    if c1 == 91 then -- '['
      if line == "[Desktop Entry]" then
        in_de = true
      elseif in_de then
        -- Once we leave [Desktop Entry], skip remaining [Desktop Action ...] sections.
        break
      end
    elseif in_de and c1 ~= 35 then -- not '#'
      local eq = line:find("=", 1, true)
      if eq then
        local k = line:sub(1, eq - 1)
        if k == "Type" or k == "Name" or k == "GenericName" or k == "Comment"
          or k == "Keywords" or k == "Icon" or k == "Exec" or k == "Path"
          or k == "Terminal" or k == "Categories" or k == "NoDisplay"
          or k == "Hidden" or k == "TryExec" or k == "OnlyShowIn"
          or k == "NotShowIn"
        then
          entry[k] = line:sub(eq + 1)
        end
      end
    end
  end
  f:close()
  return entry
end

local function desktop_env_set()
  local cur = os.getenv("XDG_CURRENT_DESKTOP") or ""
  local set = {}
  for item in cur:gmatch("[^:]+") do
    if item ~= "" then
      set[item:lower()] = true
    end
  end
  return set
end

local function desktop_allowed(entry, cur_desktops)
  if entry.OnlyShowIn and entry.OnlyShowIn ~= "" then
    local ok = false
    for item in entry.OnlyShowIn:gmatch("[^;]+") do
      if cur_desktops[item:lower()] then
        ok = true
        break
      end
    end
    if not ok then
      return false
    end
  end
  if entry.NotShowIn and entry.NotShowIn ~= "" then
    for item in entry.NotShowIn:gmatch("[^;]+") do
      if cur_desktops[item:lower()] then
        return false
      end
    end
  end
  return true
end

local function classify_app(filename, categories_str)
  local ov = CONFIG.overrides[filename]
  if ov then
    return { ov }
  end

  local raw_cats = {}
  if categories_str and categories_str ~= "" then
    for c in categories_str:gmatch("[^;]+") do
      c = c:match("^%s*(.-)%s*$")
      if c ~= "" then
        raw_cats[c] = true
      end
    end
  end

  local matched = {}
  local fallback_id = nil
  for _, cat in ipairs(CONFIG.categories) do
    if cat.fallback then
      fallback_id = cat.id
    elseif cat.match then
      for key in pairs(cat.match) do
        if raw_cats[key] then
          matched[#matched + 1] = cat.id
          break
        end
      end
      if not CONFIG.multi_category and #matched > 0 then
        break
      end
    end
  end

  if #matched == 0 and fallback_id then
    matched[1] = fallback_id
  end
  return matched
end

local function compute_fingerprint(script_path, app_dirs)
  local parts = {
    "v1",
    stat_stamp(script_path),
    os.getenv("XDG_CURRENT_DESKTOP") or "",
  }
  for _, dir in ipairs(app_dirs) do
    parts[#parts + 1] = stat_stamp(dir)
  end
  return table.concat(parts, "|")
end

local function serialize_index(fingerprint, buckets)
  local out = {}
  out[#out + 1] = "return {\n"
  out[#out + 1] = "  fingerprint = " .. string.format("%q", fingerprint) .. ",\n"
  out[#out + 1] = "  buckets = {\n"
  for _, cat in ipairs(CONFIG.categories) do
    local list = buckets[cat.id] or {}
    out[#out + 1] = "    [" .. string.format("%q", cat.id) .. "] = {\n"
    for _, item in ipairs(list) do
      out[#out + 1] = string.format(
        "      {%q,%q,%q,%q},\n",
        item.name,
        item.icon,
        item.meta,
        item.path
      )
    end
    out[#out + 1] = "    },\n"
  end
  out[#out + 1] = "  },\n"
  out[#out + 1] = "}\n"
  return table.concat(out)
end

local function build_and_save_index(fingerprint, app_dirs)
  local buckets = {}
  for _, cat in ipairs(CONFIG.categories) do
    buckets[cat.id] = {}
  end

  local cur_desktops = desktop_env_set()
  local path_dirs = build_path_dirs()
  local seen_files = {}

  for _, dir in ipairs(app_dirs) do
    for fname in lfs.dir(dir) do
      if fname:sub(-8) == ".desktop" and not seen_files[fname] then
        seen_files[fname] = true
        local fullpath = dir .. "/" .. fname
        local entry = parse_desktop_file(fullpath)
        if entry
          and entry.Type == "Application"
          and entry.Name and entry.Name ~= ""
          and entry.Exec and entry.Exec ~= ""
          and entry.NoDisplay ~= "true"
          and entry.Hidden ~= "true"
          and desktop_allowed(entry, cur_desktops)
          and is_executable(entry.TryExec, path_dirs)
        then
          local exec_bin = (entry.Exec:match('^"([^"]+)"') or entry.Exec:match("^(%S+)") or "")
          exec_bin = exec_bin:match("([^/]+)$") or exec_bin
          local meta_parts = {}
          if entry.GenericName and entry.GenericName ~= "" then
            meta_parts[#meta_parts + 1] = entry.GenericName
          end
          if entry.Keywords and entry.Keywords ~= "" then
            meta_parts[#meta_parts + 1] = entry.Keywords:gsub(";", " ")
          end
          if exec_bin ~= "" then
            meta_parts[#meta_parts + 1] = exec_bin
          end

          local item = {
            name = sanitize_field(entry.Name),
            icon = sanitize_field(entry.Icon or ""),
            meta = sanitize_field(table.concat(meta_parts, " ")),
            path = fullpath,
          }

          for _, cat_id in ipairs(classify_app(fname, entry.Categories)) do
            local b = buckets[cat_id]
            if b then
              b[#b + 1] = item
            end
          end
        end
      end
    end
  end

  for _, list in pairs(buckets) do
    table.sort(list, function(a, b)
      local la, lb = a.name:lower(), b.name:lower()
      if la ~= lb then
        return la < lb
      end
      return a.name < b.name
    end)
  end

  ensure_dir(CACHE_DIR)
  local tmp = CACHE_FILE .. ".tmp." .. tostring(os.time())
  local fh = io.open(tmp, "w")
  if fh then
    fh:write(serialize_index(fingerprint, buckets))
    fh:close()
    os.rename(tmp, CACHE_FILE)
  end

  -- Convert to compact array format matching cache schema.
  local compact = {}
  for id, list in pairs(buckets) do
    local out = {}
    for i, item in ipairs(list) do
      out[i] = { item.name, item.icon, item.meta, item.path }
    end
    compact[id] = out
  end
  return compact
end

local function load_buckets(script_path)
  local app_dirs = get_application_dirs()
  local fingerprint = compute_fingerprint(script_path, app_dirs)

  local ok, cached = pcall(dofile, CACHE_FILE)
  if ok and type(cached) == "table" and cached.fingerprint == fingerprint and type(cached.buckets) == "table" then
    return cached.buckets
  end

  return build_and_save_index(fingerprint, app_dirs)
end

-- Parse Freedesktop Exec= string into argv list and strip/expand field codes.
local function parse_exec_argv(exec_str, entry, desktop_path)
  local tokens = {}
  local cur = {}
  local in_token = false
  local in_double = false
  local in_single = false
  local i = 1
  local len = #exec_str

  while i <= len do
    local ch = exec_str:sub(i, i)
    if in_double then
      if ch == "\\" and i < len then
        local nxt = exec_str:sub(i + 1, i + 1)
        if nxt == '"' or nxt == "`" or nxt == "$" or nxt == "\\" then
          cur[#cur + 1] = nxt
          i = i + 2
        else
          cur[#cur + 1] = ch
          i = i + 1
        end
      elseif ch == '"' then
        in_double = false
        i = i + 1
      else
        cur[#cur + 1] = ch
        i = i + 1
      end
    elseif in_single then
      if ch == "'" then
        in_single = false
      else
        cur[#cur + 1] = ch
      end
      i = i + 1
    else
      if ch == '"' then
        in_double = true
        in_token = true
        i = i + 1
      elseif ch == "'" then
        in_single = true
        in_token = true
        i = i + 1
      elseif ch == "\\" and i < len then
        cur[#cur + 1] = exec_str:sub(i + 1, i + 1)
        in_token = true
        i = i + 2
      elseif ch:match("%s") then
        if in_token then
          tokens[#tokens + 1] = table.concat(cur)
          cur = {}
          in_token = false
        end
        i = i + 1
      else
        cur[#cur + 1] = ch
        in_token = true
        i = i + 1
      end
    end
  end
  if in_token then
    tokens[#tokens + 1] = table.concat(cur)
  end

  local argv = {}
  for _, tok in ipairs(tokens) do
    if tok == "%f" or tok == "%F" or tok == "%u" or tok == "%U"
      or tok == "%d" or tok == "%D" or tok == "%n" or tok == "%N"
      or tok == "%v" or tok == "%m"
    then
      -- Omit file/URL placeholder arguments when launching without files.
    elseif tok == "%i" then
      if entry.Icon and entry.Icon ~= "" then
        argv[#argv + 1] = "--icon"
        argv[#argv + 1] = entry.Icon
      end
    elseif tok == "%c" then
      argv[#argv + 1] = entry.Name or ""
    elseif tok == "%k" then
      argv[#argv + 1] = desktop_path or ""
    else
      local expanded = tok:gsub("%%([fFuUdDnNvmick%%])", function(code)
        if code == "%" then
          return "%"
        elseif code == "c" then
          return entry.Name or ""
        elseif code == "k" then
          return desktop_path or ""
        end
        return ""
      end)
      if expanded ~= "" then
        argv[#argv + 1] = expanded
      end
    end
  end

  if entry.Terminal == "true" and #argv > 0 then
    local wrapped = { CONFIG.terminal, "-e" }
    for _, a in ipairs(argv) do
      wrapped[#wrapped + 1] = a
    end
    argv = wrapped
  end

  return argv
end

local function sh_quote(s)
  return "'" .. s:gsub("'", "'\\''") .. "'"
end

local function build_launch_command(desktop_path)
  local entry = parse_desktop_file(desktop_path)
  if not entry or not entry.Exec or entry.Exec == "" then
    return nil
  end
  local argv = parse_exec_argv(entry.Exec, entry, desktop_path)
  if #argv == 0 then
    return nil
  end

  local escaped = {}
  for i, a in ipairs(argv) do
    escaped[i] = sh_quote(a)
  end

  local prefix = ""
  if entry.Path and entry.Path ~= "" and lfs.attributes(entry.Path, "mode") == "directory" then
    prefix = "cd " .. sh_quote(entry.Path) .. " && "
  end

  return prefix .. "setsid -f " .. table.concat(escaped, " ") .. " </dev/null >/dev/null 2>&1"
end

local function sync_modes_and_print(script_path)
  ensure_dir(MODES_DIR)

  local valid = {}
  local modes = { "drun" }

  for _, cat in ipairs(CONFIG.categories) do
    local link_name = "cat-" .. cat.id
    local link_path = MODES_DIR .. "/" .. link_name
    valid[link_name] = true

    local cur_target = lfs.symlinkattributes(link_path, "target")
    if cur_target ~= script_path then
      os.remove(link_path)
      lfs.link(script_path, link_path, true)
    end

    modes[#modes + 1] = format_label(cat) .. ":" .. link_path
  end

  -- Clean up stale mode symlinks when categories are removed from CONFIG.
  for fname in lfs.dir(MODES_DIR) do
    if fname:sub(1, 4) == "cat-" and not valid[fname] then
      os.remove(MODES_DIR .. "/" .. fname)
    end
  end

  io.write(format_label(CONFIG.drun), "\n")
  io.write(table.concat(modes, ","), "\n")
end

local function emit_category_rows(script_path, cat_id)
  local buckets = load_buckets(script_path)
  local list = buckets[cat_id] or {}
  io.write("\0no-custom\x1ftrue\n")
  for _, item in ipairs(list) do
    local name, icon, meta, path = item[1], item[2], item[3], item[4]
    local opts = {}
    -- Only emit icon option when the desktop entry actually defines an icon.
    if icon ~= "" then
      opts[#opts + 1] = "icon\x1f" .. icon
    end
    if meta ~= "" then
      opts[#opts + 1] = "meta\x1f" .. meta
    end
    opts[#opts + 1] = "info\x1f" .. path
    io.write(name, "\0", table.concat(opts, "\x1f"), "\n")
  end
end

-- ===================== Entrypoint =====================
local raw_script = abspath(os.getenv("ROFI_CAT_PROG") or arg[0] or "")
local mode_target = abspath(os.getenv("ROFI_CAT_WRAPPER") or raw_script)
local lua_source = abspath(arg[0] or raw_script)

if arg[1] == "--modes" then
  sync_modes_and_print(mode_target)
  os.exit(0)
elseif arg[1] == "--dry-run-exec" and arg[2] then
  local cmd = build_launch_command(arg[2])
  if cmd then
    io.write(cmd, "\n")
    os.exit(0)
  else
    os.exit(1)
  end
end

local retv = os.getenv("ROFI_RETV") or "0"
if retv == "1" then
  local desktop_path = os.getenv("ROFI_INFO") or ""
  if desktop_path ~= "" then
    local cmd = build_launch_command(desktop_path)
    if cmd then
      os.execute(cmd)
    end
  end
  os.exit(0)
end

local prog = raw_script:match("([^/]+)$") or ""
local cat_id = prog:match("^cat%-(.+)$")
if not cat_id then
  cat_id = CONFIG.categories[1] and CONFIG.categories[1].id or "other"
end

local canonical_script = resolve_symlink_chain(lua_source)
emit_category_rows(canonical_script, cat_id)
