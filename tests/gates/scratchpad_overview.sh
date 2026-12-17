#!/usr/bin/env bash
# scratchpad_overview -- the overview's toggle (Super) hides a shown scratchpad, animated, as it opens the overview, and as it closes one the scratchpad was opened over.
# Protects (owner, 2026-12-11: "pressing super should close scratchpad (with
# the close animation) as it opens overview ... or as it closes overview (if
# overview was open before I opened scratchpad)").
# general:scratchpad_close_with_overview, on by default. The toggle is the
# dispatcher Super is bound to (hl.plugin.hyprdrive.overview("toggle")).
# Fixtures: kitty b on desktop 1; kitty s (magenta) in special:scratchpad.
# Asserts:
#   A. scratchpad up, toggle: the overview opens, the scratchpad is hidden, the
#      keyboard is not left on s; s is still drawn just after the press and gone
#      once the animation is over (the close animation plays over the overview)
#   B. ... the overview closed again by the toggle: the scratchpad stays down
#   C. overview up first, then the scratchpad opened over it (with
#      general:scratchpad_closes_overview off), toggle: the overview closes and
#      the scratchpad is hidden, still hidden 1.5 s later
#   D. the setting off: the scratchpad stays up as the overview opens (the
#      overview's close puts it away, as it always did)
# Control (--control: the setting off for A..C): A, B and C fail.
source "$(dirname "$0")/lib.sh"
gate_begin spo

toggle_sp() { ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'; }
special() { J monitors | jq -r '.[0].specialWorkspace.name'; }
ov() { hq dispatch "hl.plugin.hyprdrive.overview(\"$1\")" >/dev/null 2>&1; }
nov() { dbg gesture state | grep -o '[0-9] overview(s) open' | cut -c1; }
active() { J activewindow | jq -r '.class'; }
# magenta FILE: pixels of s's background, faded too (it fades out over what
# is under it: red and blue alike, both well above green)
magenta() {
    python3 -P - "$1" <<'PY'
import sys
from PIL import Image
import numpy as np
a = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
r, g, b = a[:, :, 0], a[:, :, 1], a[:, :, 2]
print(int(((r - g > 40) & (b - g > 40) & (np.abs(r - b) < 40)).sum()))
PY
}
setup() {
    rig_start; trace_on
    [ "${CONTROL:-0}" = 1 ] || [ "${1:-on}" = off ] && cfg '{plugin={hyprdrive={general={scratchpad_close_with_overview=false}}}}'
    go 1; kw b
    $R win kitty -o cursor_blink_interval=0 -o remember_window_size=no -o initial_window_width=900 -o initial_window_height=600 \
        -o background=#ff00ff --class s >/dev/null
    wait_for 5 '[ -n "$(addr_of s)" ]' || echo "warn: s never mapped"
    ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of s)]], workspace = \"special:scratchpad\", follow = false }))"
    sleep 0.8; focus "$(addr_of b)"; sleep 0.3
}

# A + B
setup
toggle_sp; sleep 1
SHOT_SETTLE=0 shot "$GOUT/a0.png"; M0=$(magenta "$GOUT/a0.png")
check "A: the scratchpad is up, s drawn" "$(is "$(special)" "special:scratchpad")" "special=$(special), magenta $M0"
ov toggle; SHOT_SETTLE=0 shot "$GOUT/a1.png"; M1=$(magenta "$GOUT/a1.png")
sleep 1.2; SHOT_SETTLE=0 shot "$GOUT/a2.png"; M2=$(magenta "$GOUT/a2.png")
check "A: toggle: the overview open, the scratchpad hidden" "$(is "$(nov) $(special)" "1 ")" "overviews $(nov), special '$(special)'"
check "A: ... the keyboard not left on s" "$([ "$(active)" != s ] && echo 1 || echo 0)" "active $(active)"
check "A: ... s still drawn just after the press (the close animation), gone after it" \
    "$([ "$M0" -gt 2000 ] && [ "$M1" -gt 200 ] && [ "$M2" -lt 50 ] && echo 1 || echo 0)" "magenta before $M0, just after $M1, +1.2 s $M2"
ov toggle; sleep 1.5
check "B: the toggle closes the overview: the scratchpad stays down" "$(is "$(nov) $(special)" "0 ")" "overviews $(nov), special '$(special)'"
rig_stop

# C -- with general:scratchpad_closes_overview off: on (the default, owner
# 2026-12-17) the scratchpad closes the overview as it opens, and C cannot arise
# (scratchpad_zoom_exit.sh covers that).
setup
cfg '{plugin={hyprdrive={general={scratchpad_closes_overview=false}}}}'; sleep 0.3
ov toggle; sleep 1.2; toggle_sp; sleep 1
check "C: overview up, the scratchpad opened over it" "$(is "$(nov) $(special)" "1 special:scratchpad")" "overviews $(nov), special '$(special)'"
ov toggle; sleep 0.3; C1=$(special); sleep 1.5
check "C: toggle: the overview closes, the scratchpad hidden, still hidden 1.5 s later" "$(is "$(nov) $C1|$(special)" "0 |")" "overviews $(nov), special '$C1' then '$(special)'"
rig_stop

# D
if [ "${CONTROL:-0}" = 1 ]; then subskip D "the control turns the setting off for every step"; else
setup off
toggle_sp; sleep 1; ov toggle; sleep 1.2; D1=$(special)
check "D: the setting off: the scratchpad stays up over the overview" "$(is "$(nov) $D1" "1 special:scratchpad")" "overviews $(nov), special '$D1'"
rig_stop
fi

gate_end
