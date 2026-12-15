-- hyprdrive fragment 00-plugin -- load the plugin, and the guard every later
-- fragment uses.
--
-- MACHINE-OWNED above the raw-snippet marker; USER-OWNED below it. Everything
-- above BEGIN is rewritten wholesale when this fragment is regenerated;
-- everything between BEGIN and END is carried across verbatim. Put hand edits
-- THERE, not here.

local function file_exists(path)
    local f = io.open(path, "r")
    if f then
        f:close()
        return true
    end
    return false
end

local home = os.getenv("HOME") or ""
local so = os.getenv("HYPRDRIVE_SO")
if not (so and file_exists(so)) then
    for _, path in ipairs({
        home .. "/.local/lib/hyprdrive/hyprdrive.so",
        home .. "/Projects/hyprdrive-omarchy/hyprdrive.so",
    }) do
        if file_exists(path) then
            so = path
            break
        end
    end
end

-- hl.plugin.load is PARSE-TIME only: this line is what makes the plugin survive
-- a reboot, and it is a no-op on `hyprctl reload`. Manual equivalent:
--   hyprctl plugin load ~/.local/lib/hyprdrive/hyprdrive.so
if so then
    hl.plugin.load(so)
end

-- hl.config runs at parse time and the plugin:hyprdrive:* keys do not exist
-- until the .so has registered them, so an unguarded config block throws
-- "unknown config key" for every property on boot and on reload.
-- pairs() not ipairs(): omarchy-menu-keybindings scans this file with a stub
-- `hl` whose __index always returns a value, and ipairs never terminates on
-- that table. Super+K (the keybindings menu) hung in this loop.
function hyprdrive_loaded()
    local ok, plugins = pcall(function()
        return hl.get_loaded_plugins()
    end)
    if not ok or type(plugins) ~= "table" then
        return false
    end
    for _, v in pairs(plugins) do
        if (type(v) == "table" and v.name or v) == "hyprdrive" then
            return true
        end
    end
    return false
end

-- OMARCHY'S PER-MONITOR WORKSPACE BLOCKS (4.5+: monitor-workspaces.lua gives
-- each monitor ten desktop numbers of its own). The plugin numbers each
-- monitor's desktops inside its block when Omarchy's module is loaded, and on
-- one global row otherwise. Said at parse and again on hyprland.start /
-- config.reloaded, so it does not matter whether this fragment is sourced
-- before or after omarchy.lua; the plugin forgets it before every parse.
local function hd_blocks()
    local mw = package.loaded["default.hypr.monitor-workspaces"]
    local slots = type(mw) == "table" and (tonumber(mw.slots) or 10) or 0
    pcall(function()
        hl.plugin.hyprdrive.workspace_blocks(slots)
    end)
end
hd_blocks()
pcall(function()
    hl.on("hyprland.start", hd_blocks)
    hl.on("config.reloaded", hd_blocks)
end)

-- OMARCHY'S OWN GESTURES AND DOCK (Omarchy 4.6+). Omarchy registers its
-- touchpad gestures (default/hypr/gestures.lua) before these fragments run,
-- and Hyprland keeps the first gesture on a set of fingers and a direction,
-- so its 3-finger swipes (qconsole up, the menu down, desktops sideways) won
-- over Hyprdrive's. While Hyprdrive is loaded every one of them is unset
-- here, before 30-keybinds.lua and 35-gestures.lua register Hyprdrive's;
-- the list is read from Omarchy's file, so gestures a later Omarchy adds go
-- too. plugin:hyprdrive:gestures:omarchy_gestures = true keeps them. That key
-- is read from the panel's store: 40-panel.lua, which sets it, runs after
-- the gestures are registered.
local function hd_panel_bool(key, default)
    local state = (os.getenv("XDG_STATE_HOME") or (home .. "/.local/state")) .. "/hyprdrive/panel.json"
    local f = io.open(state, "r")
    if not f then
        return default
    end
    local text = f:read("*a") or ""
    f:close()
    local v = text:match('"' .. key:gsub("%p", "%%%0") .. '"%s*:%s*(%a+)')
    if v == "true" then
        return true
    elseif v == "false" then
        return false
    end
    return default
end

if hyprdrive_loaded() and _G.omarchy_default_gestures ~= false
    and not hd_panel_bool("plugin:hyprdrive:gestures:omarchy_gestures", false) then
    local f = io.open((os.getenv("OMARCHY_PATH") or "/usr/share/omarchy") .. "/default/hypr/gestures.lua", "r")
    if f then
        local text = f:read("*a") or ""
        f:close()
        for line in text:gmatch("[^\n]+") do
            if not line:match("^%s*%-%-") then
                local fingers, direction = line:match('hl%.gesture%(%s*{%s*fingers%s*=%s*(%d+)%s*,%s*direction%s*=%s*"(%a+)"')
                if fingers then
                    pcall(function()
                        hl.gesture({ fingers = tonumber(fingers), direction = direction, action = "unset" })
                    end)
                end
            end
        end
    end
end

-- Omarchy's dock (the shell plugin omarchy.dock) is off while Hyprdrive is
-- loaded and back once it is not, unless plugin:hyprdrive:dock:omarchy_dock
-- keeps it; a dock you turned off yourself stays off. The panel's helper does
-- it through Omarchy's own command, in the background, as Hyprland starts and
-- after every reload.
local function hd_omarchy_sync()
    local panel
    for _, path in ipairs({
        (os.getenv("XDG_CONFIG_HOME") or (home .. "/.config")) .. "/omarchy/plugins/dragos.hyprdrive/ui/bin/hdpanel",
        home .. "/Projects/hyprdrive-omarchy/ui/bin/hdpanel",
    }) do
        if file_exists(path) then
            panel = path
            break
        end
    end
    if not panel then
        return
    end
    local cmd = "'" .. panel:gsub("'", "'\\''") .. "' omarchy-sync " .. (hyprdrive_loaded() and "on" or "off")
    pcall(function()
        hl.dispatch(hl.dsp.exec_cmd(cmd))
    end)
end
pcall(function()
    hl.on("hyprland.start", hd_omarchy_sync)
    hl.on("config.reloaded", hd_omarchy_sync)
end)
