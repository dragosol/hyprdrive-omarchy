#!/usr/bin/env python3
"""Settings > General > Show tray icon, on hdpanel's side, without a compositor.

The plugin starts and stops the tray helper on a config reload, and the
Omarchy bar button re-reads the setting on one; a live hl.config is neither.
So hdpanel must reload when this key changes -- once, not twice -- and not for
the keys beside it:
  - set false: stored, written into 40-panel.lua, ONE `hyprctl reload`;
  - set true again: one more;
  - another General switch: no reload;
  - Restore defaults of General: back on, one reload;
  - default on (KEY_META, as in Config.cpp: config_defaults_test checks those agree);
  - never part of an AC/battery profile: not saved, not applied.
Touches nothing real: a temp state dir and fragment dir, a fake hyprctl.
"""
import atexit
import importlib.util
import os
import shutil
import pathlib
import sys
import tempfile
from importlib.machinery import SourceFileLoader

ROOT = pathlib.Path(__file__).resolve().parent.parent
KEY = "plugin:hyprdrive:general:tray_icon"
fails = checks = 0


def check(name, ok, detail=""):
    global fails, checks
    checks += 1
    if not ok:
        fails += 1
        print("FAIL", name, detail)


tmp = pathlib.Path(tempfile.mkdtemp(prefix="hd-tray-setting-"))
atexit.register(shutil.rmtree, str(tmp), True)
os.environ["XDG_STATE_HOME"] = str(tmp / "state")
os.environ["HYPRDRIVE_FRAGMENTS"] = str(tmp / "frag")
os.environ["XDG_RUNTIME_DIR"] = str(tmp / "run")
os.environ["HYPRLAND_INSTANCE_SIGNATURE"] = "__none__"
(tmp / "frag").mkdir(mode=0o700)
_loader = SourceFileLoader("hdpanel_tray", str(ROOT / "ui" / "bin" / "hdpanel"))
hd = importlib.util.module_from_spec(importlib.util.spec_from_loader("hdpanel_tray", _loader))
_loader.exec_module(hd)

CALLS = []


def fake_hyprctl(*args):
    CALLS.append(args)
    return "" if args and args[0] in ("--batch", "binds") else "ok"


hd.hyprctl = fake_hyprctl
hd.apply_live_many = lambda *a, **k: True
hd.eval_lua = lambda code: (CALLS.append(("eval", code)), True)[1]


def reloads():
    return sum(1 for c in CALLS if c == ("reload",))


meta = next((m for m in hd.KEY_META if m["key"] == KEY), None)
check("the key is in KEY_META", meta is not None)
check("default on", meta is not None and meta["default"] is True and meta["kind"] == "bool")
check("in the General section", meta is not None and meta["group"] == "general")

n = reloads()
hd.set_keys([(KEY, "false")])
frag = (tmp / "frag" / hd.PANEL_FRAG).read_text()
check("set false: stored", hd.load_store()["keys"].get(KEY) is False)
check("set false: written into 40-panel.lua", "tray_icon = false" in frag, frag[-400:])
check("set false: one reload", reloads() - n == 1, CALLS)
n = reloads()
hd.set_keys([(KEY, "true")])
check("set true: one reload", reloads() - n == 1, CALLS)
n = reloads()
hd.set_keys([("plugin:hyprdrive:general:scratchpad_bar_exit", "false")])
check("another General switch: no reload", reloads() - n == 0, CALLS)

hd.set_keys([(KEY, "false")])
n = reloads()
hd.reset_keys(hd.load_store(), "general")
check("Restore defaults (General): the key leaves the store", KEY not in hd.load_store().get("keys", {}))
check("Restore defaults (General): one reload", reloads() - n == 1, CALLS)

check("not part of a power profile", not hd.profile_key(KEY))
store = hd.load_store()
store.setdefault("profiles", {})["battery"] = {KEY: False}
store.setdefault("keys", {}).pop(KEY, None)
hd.save_store(store)
hd.apply_profile("battery")
check("a profile that names it does not apply it", KEY not in hd.load_store().get("keys", {}))

if fails:
    print("tray_setting_test: %d of %d checks FAILED" % (fails, checks))
    sys.exit(1)
print("tray_setting_test: OK -- %d checks" % checks)
