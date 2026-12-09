#!/usr/bin/env python3
"""Every value a settings slider can write to a float key is one Hyprland takes (#21).

The panel's "Overview size" slider tops out at 0.9 and wrote `scale = 0.9`, which
Hyprland refused ("value 0.90 is more than the maximum of 0.90"): it compares the
Lua double against the bound stored as a float, and 0.9F is 0.89999998. The key
then kept its default (0.82) while the panel showed 0.9. Config.cpp now
registers every float key through luaRange (src/core/LuaRange.hpp), each bound
one float step wider.

For each slider on a registered float key (ui/Schema.js), every value its snap()
(ui/HyprdrivePanel.qml) can produce is checked against Hyprland's comparison
with the widened float bounds, and the slider's own range must lie inside the
registered one. The same check with the UNWIDENED bounds must refuse some of
them (the bug), or this test could not see it.
"""
import math
import pathlib
import re
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts" / "lib"))
from configkeys import parse  # noqa: E402

PREFIX = "plugin:hyprdrive:"


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def f32_step(x, up):
    """std::nextafter on a float, toward +inf (up) or -inf."""
    bits = struct.unpack("<I", struct.pack("<f", x))[0]
    if x == 0.0:
        return struct.unpack("<f", struct.pack("<I", 1 if up else 0x80000001))[0]
    if (x > 0) == up:
        bits += 1
    else:
        bits -= 1
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def accepts(v, lo, hi):
    """CLuaConfigFloat::parse: `data < *m_min` / `data > *m_max`, double vs float."""
    return not (lo is not None and v < lo) and not (hi is not None and v > hi)


def snap_values(lo, hi, step):
    """Every value HyprdrivePanel.qml's snap() can return for this slider."""
    n = int(round((hi - lo) / step))
    out = set()
    for k in range(n + 1):
        s = round(k) * step + lo
        s = float("%.4f" % s)  # Number(s.toFixed(4))
        out.add(max(lo, min(hi, s)))
    return sorted(out)


reg = {}
for k in parse(str(ROOT / "src" / "core" / "Config.cpp")):
    if k.type == "float":
        reg[k.path] = k

schema = (ROOT / "ui" / "Schema.js").read_text()
sliders = re.findall(r'\{\s*type:\s*"slider",\s*key:\s*P\s*\+\s*"([^"]+)"[^}]*?min:\s*([-0-9.]+),\s*max:\s*([-0-9.]+),\s*step:\s*([-0-9.]+)', schema)

fails, checked, refused_before = [], 0, 0
float_sliders = 0
for key, smin, smax, sstep in sliders:
    k = reg.get(key)
    if k is None:
        continue  # an int key's slider: no float bound to round
    float_sliders += 1
    lo, hi, step = float(smin), float(smax), float(sstep)
    rmin = float(k.min) if k.min is not None else None
    rmax = float(k.max) if k.max is not None else None
    if rmin is not None and lo < rmin:
        fails.append("%s: slider min %s is below the registered min %s" % (key, smin, k.min))
    if rmax is not None and hi > rmax:
        fails.append("%s: slider max %s is above the registered max %s" % (key, smax, k.max))
    wmin = f32_step(f32(rmin), False) if rmin is not None else None
    wmax = f32_step(f32(rmax), True) if rmax is not None else None
    for v in snap_values(lo, hi, step):
        checked += 1
        if not accepts(v, wmin, wmax):
            fails.append("%s: the slider writes %r, Hyprland refuses it (range %s .. %s)" % (key, v, k.min, k.max))
        if not accepts(v, f32(rmin) if rmin is not None else None, f32(rmax) if rmax is not None else None):
            refused_before += 1

if float_sliders < 5:
    fails.append("only %d float sliders found in Schema.js: is the parse still right?" % float_sliders)
if refused_before == 0:
    fails.append("the unwidened bounds refused no slider value: this test cannot see #21")
if "scale" not in [s[0] for s in sliders]:
    fails.append("the Overview size slider (scale) is gone from Schema.js")

for f in fails:
    print("schema_ranges_test:", f)
if fails:
    sys.exit(1)
print("schema_ranges_test: OK -- %d values of %d float sliders accepted (%d refused before #21)" % (checked, float_sliders, refused_before))
