#!/usr/bin/env bash
# dock_super_reveal -- over a fullscreen window the dock keeps away from, Super held and the pointer at the bottom edge brings the dock out; Super let go, it goes (dock:super_reveals_over_fullscreen).
#
# Owner, fedora, 2026-12-17: "while I hold super key even in fullscreen apps
# allow me to unhide the dock if moving my cursor to bottom" -- "not unhide but
# reveal temporarily".
#
# Fixture: a red kitty, fullscreen, with dock:hide_over_fullscreen on (every
# fullscreen window keeps the dock away). The dock is measured as the share of
# NOT-red pixels in the bottom 140 px of the screen's middle third.
#   1. the pointer at the bottom edge, no key held: no dock (the share stays low)
#   2. Super held, the pointer pushed to the bottom edge: the dock is out
#   3. Super let go: the dock is gone again
#   4. no overview opened by that Super (the tap was spent)
#   5. dock:super_reveals_over_fullscreen = false: Super held at the edge, no dock
# Control: the build before this change (GATE_SO=<old build>): 2 fails there.
source "$(dirname "$0")/lib.sh"
gate_begin dsr
rig_start
cfg '{plugin={hyprdrive={dock={autohide=true, hide_over_fullscreen=true}}}}'
go 1

notred() {
    python3 -P - "$1" <<'PY'
import sys
from PIL import Image
import numpy as np
a = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
h, w, _ = a.shape
band = a[h - 140:h, w // 3:2 * w // 3]
red = (band[..., 0] > 150) & (band[..., 1] < 80) & (band[..., 2] < 80)
print(int(round(100 * (1 - red.mean()))))
PY
}
nov() { dbg gesture state | grep -o '[0-9] overview(s) open' | cut -c1; }

$R win kitty -o remember_window_size=no -o background=#ff0000 -o cursor_blink_interval=0 --class red >/dev/null
wait_for 5 '[ -n "$(addr_of red)" ]'
fs "$(addr_of red)" set; sleep 1.2
check "0: the red window is fullscreen" "$(is "$(win red .fullscreen)" 2)" "fullscreen=$(win red .fullscreen)"
edge() { $R ptr move 960 1000 >/dev/null; sleep 0.1; $R ptr move 960 1079 >/dev/null; sleep 0.1; $R ptr rel 0 30 30 6 >/dev/null 2>&1; sleep 1.2; }

edge; shot "$GOUT/plain.png"; P1=$(notred "$GOUT/plain.png")
check "1: no key held, the pointer at the bottom: no dock over the fullscreen window" "$(le "$P1" 3)" "not-red ${P1}%"

$R down Super >/dev/null; sleep 0.2
edge; shot "$GOUT/super.png"; P2=$(notred "$GOUT/super.png")
check "2: Super held, the pointer at the bottom: the dock is out" "$(ge "$P2" 10)" "not-red ${P2}%"

$R up Super >/dev/null; sleep 1.4
shot "$GOUT/after.png"; P3=$(notred "$GOUT/after.png")
check "3: Super let go: the dock is gone" "$(le "$P3" 3)" "not-red ${P3}%"
check "4: letting go of that Super opened no overview" "$(is "$(nov)" 0)" "overviews $(nov)"

cfg '{plugin={hyprdrive={dock={super_reveals_over_fullscreen=false}}}}'; sleep 0.3
$R down Super >/dev/null; sleep 0.2
edge; shot "$GOUT/off.png"; P5=$(notred "$GOUT/off.png")
$R up Super >/dev/null; sleep 0.8
check "5: super_reveals_over_fullscreen off: no dock" "$(le "$P5" 3)" "not-red ${P5}%"
[ "$(nov)" = 1 ] && hq dispatch 'hl.plugin.hyprdrive.overview("toggle")' >/dev/null 2>&1

gate_end
