#!/usr/bin/env python3
"""30-keybinds.lua's factory gestures (#21): a refusal because the gesture is
already there is not an error; every other refusal still is.

Hyprland refuses a second registration of the same gesture ("Gesture will be
overshadowed by a previous gesture. Previous UP shadows new UP"), and the
unwrapped call threw, which stopped the rest of the fragment. The issue saw it
at an Omarchy login on Hyprland 0.57, with the fragment's gestures already
registered once in the same parse.

The fragment runs here under the system `lua` against a stand-in `hl` whose
gesture() refuses a duplicate in Hyprland's words:
  * run twice in one "parse": no error, each gesture registered once, and the
    second run reaches the end of the file (its binds are made again);
  * a refusal that is NOT a duplicate (a bad direction) still raises;
  * a plugin that refuses canvas_zoom still falls back to the plain down swipe.
Skipped where there is no lua interpreter.
"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
FRAGMENT = ROOT / "config" / "hyprdrive" / "30-keybinds.lua"

LUA = next((shutil.which(n) for n in ("lua5.5", "lua5.4", "lua", "luajit") if shutil.which(n)), None)
if not LUA:
    print("keybinds_gesture_test: SKIP -- no lua interpreter")
    sys.exit(0)

DRIVER = r'''
local fragment, mode = arg[1], arg[2]
local registered, order, binds = {}, {}, 0
local function any()
    return setmetatable({}, { __call = function() return any() end, __index = function() return any() end })
end
hl = setmetatable({}, { __index = function() return any() end })
hl.bind = function() binds = binds + 1 end
hl.unbind = function() end
hl.define_submap = function(_, fn) fn() end
local hd = setmetatable({}, { __index = function() return function() return "action" end end })
hd.gesture = function(spec)
    local dir = string.upper(spec.direction)
    if mode == "other" and dir == "UP" then
        error("gesture: Invalid direction", 0)
    end
    if mode == "no_zoom" and spec.action == "canvas_zoom" then
        error("gesture: unknown action canvas_zoom", 0)
    end
    local key = tostring(spec.fingers) .. dir
    if registered[key] then
        -- Hyprland 0.56/0.57 TrackpadGestures.cpp, through the plugin's Lua call
        error("gesture: Gesture will be overshadowed by a previous gesture. Previous " .. dir .. " shadows new " .. dir, 0)
    end
    registered[key] = spec.action or "overview"
    order[#order + 1] = key .. ":" .. (spec.action or "overview")
end
hl.plugin = { hyprdrive = hd }
function hyprdrive_loaded() return true end

local runs = (mode == "twice") and 2 or 1
local per = {}
for i = 1, runs do
    local before = binds
    local ok, err = pcall(dofile, fragment)
    if not ok then
        print("ERROR " .. tostring(err))
        os.exit(0)
    end
    per[i] = binds - before
end
print("OK " .. table.concat(order, ",") .. " binds=" .. table.concat(per, "/"))
'''

failed = checks = 0


def expect(ok, what):
    global failed, checks
    checks += 1
    if not ok:
        failed += 1
        print("keybinds_gesture_test: FAIL " + what)


def run(mode):
    with tempfile.TemporaryDirectory() as cfg:
        (pathlib.Path(cfg) / "hypr" / "hyprdrive").mkdir(parents=True)  # no 35-gestures.lua: the factory defaults
        drv = pathlib.Path(cfg) / "driver.lua"
        drv.write_text(DRIVER)
        env = dict(os.environ, XDG_CONFIG_HOME=cfg)
        r = subprocess.run([LUA, str(drv), str(FRAGMENT), mode], capture_output=True, text=True, env=env, timeout=30)
        return (r.stdout + r.stderr).strip()


out = run("once")
expect(out.startswith("OK 3UP:overview,3DOWN:canvas_zoom "), "one parse: %s" % out)

out = run("twice")
expect(out.startswith("OK 3UP:overview,3DOWN:canvas_zoom "), "twice in one parse: no error, each gesture once: %s" % out)
if out.startswith("OK "):
    first, second = out.rsplit("binds=", 1)[1].split("/")
    expect(first == second, "the second run reaches the end of the file (binds %s then %s)" % (first, second))

out = run("other")
expect(out.startswith("ERROR ") and "Invalid direction" in out, "any other refusal still raises: %s" % out)

out = run("no_zoom")
expect(out.startswith("OK 3UP:overview,3DOWN:overview "), "no canvas_zoom: the plain down swipe: %s" % out)

if failed:
    sys.exit(1)
print("keybinds_gesture_test: OK -- %d checks (%s)" % (checks, os.path.basename(LUA)))
