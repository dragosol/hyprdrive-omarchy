#!/usr/bin/env bash
# dock_menu_unchanged -- with nothing typed, a dock menu is pixel for pixel what it was before type-to-filter.
# Protects (owner, 2026-11-26): "the dock context menu filter should only
# appear when I start typing, of course" -- no field, no reserved room, the
# menu as it always was until the first key.
# Needs the build from before the feature: GATE_BASE_SO=<a build of rel/1.9.69,
# c99784d> (native) or <d22509d6> (Omarchy); without it the gate skips.
# The same rig, fixtures, pointer path and theme run twice -- the base build,
# then the build under test -- and the shots are compared over the menu's box
# (the larger of the two boxes, so a grown plate counts):
#   1. appb (one window): the boxes are the same, and < 0.2% of its pixels
#      differ by more than 8 levels (the live kitty under the frost may tick)
#   2. the Trash: the same
#   3. sensitivity, in the same run: the build under test with "q" typed into
#      appb's menu differs from the base by more than 2% (the pill and the
#      rows' fold are seen) -- a compare that cannot see the field fails here
# Control (--control): the build under test is shot with "q" typed for 1 and
# 2 as well, so 1 and 2 must fail.
source "$(dirname "$0")/lib.sh"
gate_begin dmu
[ -n "${GATE_BASE_SO:-}" ] || skip "needs GATE_BASE_SO=<the build before type-to-filter>"
NEW_SO=$SO
dm() { dbg dockmenu; }
centre() { set -- $(echo "$1" | tr ',x' '  '); echo "$(( $1 + $3 / 2 )) $(( $2 + $4 / 2 ))"; }
box_of() { dm | grep -o "$1 [-0-9]*,[-0-9]* [0-9]*x[0-9]*" | head -1 | awk '{print $(NF-1), $NF}'; }
menubox() { dm | sed -n 's/^ menu [a-z]* \([-0-9]*,[-0-9]* [0-9]*x[0-9]*\).*/\1/p'; }
park() { $R ptr move $1 $2 >/dev/null; sleep 1; }
# shoot TAG ICONKEY [TYPED]: the menu of that icon, pointer parked on the icon
shoot() {
    local B; B=$(box_of "$2"); [ -n "$B" ] || { echo "none"; return; }
    park $(centre "$B"); $R ptr click right >/dev/null; sleep 1.2
    [ -n "${3:-}" ] && { $R type "$3" >/dev/null; sleep 1.2; }
    menubox > "$GOUT/$1.box"; $R shot "$GOUT/$1.png" >/dev/null 2>&1
    $R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; $R ptr move 700 200 >/dev/null; $R ptr click left >/dev/null; sleep 0.8
}
setup() {
    rig_start
    cfg '{plugin={hyprdrive={dock={autohide=false}}}}'
    $R win kitty -o cursor_blink_interval=0 -o remember_window_size=no -o initial_window_width=700 -o initial_window_height=450 --class appb --title solo >/dev/null
    sleep 2
}
# diff A B: fraction of pixels (over the union box of both shots) off by > 8
pdiff() {
    python3 -P - "$GOUT/$1.png" "$GOUT/$2.png" "$(cat "$GOUT/$1.box")" "$(cat "$GOUT/$2.box")" <<'PY'
import sys
import numpy as np
from PIL import Image
a = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
b = np.asarray(Image.open(sys.argv[2]).convert("RGB")).astype(int)
def box(s):
    p, d = s.split(); x, y = map(int, p.split(",")); w, h = map(int, d.split("x")); return x, y, w, h
x1, y1, w1, h1 = box(sys.argv[3]); x2, y2, w2, h2 = box(sys.argv[4])
x, y = min(x1, x2) - 4, min(y1, y2) - 4
X, Y = max(x1 + w1, x2 + w2) + 4, max(y1 + h1, y2 + h2) + 4
d = (np.abs(a - b).max(axis=2) > 8)[y:Y, x:X]
print(f"{d.mean():.5f}")
PY
}
lt() { python3 -c "import sys; print(1 if float('$1') < float('$2') else 0)"; }
gt() { python3 -c "import sys; print(1 if float('$1') > float('$2') else 0)"; }

SO=$GATE_BASE_SO; setup
shoot base-b "icon appb"; shoot base-t "location trash:///"
rig_stop
SO=$NEW_SO; setup
T=; [ "$CONTROL" = 1 ] && T=q
shoot new-b "icon appb" "$T"; shoot new-t "location trash:///" "$T"; shoot new-bq "icon appb" q
D1=$(pdiff base-b new-b); D2=$(pdiff base-t new-t); D3=$(pdiff base-b new-bq)
check "1: one-window menu, nothing typed: same box" "$(is "$(cat "$GOUT/base-b.box")" "$(cat "$GOUT/new-b.box")")" "base $(cat "$GOUT/base-b.box") new $(cat "$GOUT/new-b.box")"
check "1: ... and the same pixels (< 0.2% differ)" "$(lt "$D1" 0.002)" "differing $D1"
check "2: the Trash's menu, nothing typed: same box" "$(is "$(cat "$GOUT/base-t.box")" "$(cat "$GOUT/new-t.box")")" "base $(cat "$GOUT/base-t.box") new $(cat "$GOUT/new-t.box")"
check "2: ... and the same pixels (< 0.2% differ)" "$(lt "$D2" 0.002)" "differing $D2"
check "3: sensitivity: with \"q\" typed the menu differs (> 2%)" "$(gt "$D3" 0.02)" "differing $D3"
mkdir -p "${SHEETS:-/tmp/hdg-dockmenu/sheets}" && cp "$GOUT"/base-b.png "${SHEETS:-/tmp/hdg-dockmenu/sheets}/unchanged-base.png" && cp "$GOUT"/new-b.png "${SHEETS:-/tmp/hdg-dockmenu/sheets}/unchanged-new.png" 2>/dev/null
gate_end
