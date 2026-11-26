#!/usr/bin/env bash
# light_bar_text -- Omarchy's bar with no background and dark text turns light in the overview, fades with it, reverses, and leaves other bars alone.
# Protects (owner, 2026-11-26): "the topbar... if the text/icons on it is dark
# and its background is disabled, change it to light when in overview if the
# blurred background is black, which it usually is. in Omarchy only."
# (plugin:hyprdrive:light_bar_text, on by default; BarTint.hpp.)
#
# Runs with the native harness (tests/gates/lib.sh + tests/rig/headless/hl.sh
# of hyprdrive-native), gating this tree's .so: copy this file next to that
# lib.sh, then  tests/gates/run.sh --so <omarchy hyprdrive.so> light_bar_text
#
# Fixture: the REAL Omarchy shell (omarchy-shell, Quickshell), from
# $OMARCHY_SHELL (default ~/src/omarchy-shell-from-xps; SKIP without it), run
# in the rig with its own HOME: a light theme (Catppuccin Latte colours:
# background #eff1f5, foreground #4c4f69), a light wallpaper, and shell.json's
# bar. Omarchy picks a transparent bar's text with omarchy-bar-text-color
# (the wallpaper under the bar); the rig's stub of it answers the theme
# foreground -- what the real one answers over a light wallpaper -- or
# $BAR_TEXT when set (scenario B: a light-text bar).
# Asserts (1920x1080, the bar is the top 26 px; text L = the clock's text in
# the bar band -- the 90th percentile of the pixels more than 25 levels from
# the band's median, on their side of it; L = Rec.709 luma 0..255):
#   A. transparent bar, dark text (#4c4f69), over the light wallpaper:
#      1. closed: the text is darker than what is behind it
#      2. the overview open: the bar measured eligible with the theme's colours
#         (bartint: eligible=1 fg=#4c4f69 light=#eff1f5), its text is light --
#         text L >= 180 and >= 100 above the band behind it
#      3. closed again: the bar band is as it was before opening (largest
#         differing blob < 4 px)
#      4. a slowed open (anim_scale 16) turned round as soon as the recolour's
#         progress k passes 0.5, sampled from inside the rig: k rises then
#         falls, no step between samples > 0.25, at least three values in
#         0.05..0.45 on the way up (it fades, it does not pop), it turns round
#         below 0.97, and ends at 0 with the overview closed; the clock's
#         glyphs (median L where the closed bar has them) never step by more
#         than 25% of their closed->open range between samples, and peak
#         part-way (the turn-round shows on screen)
#   B. transparent bar, LIGHT text (#eff1f5): open, not eligible, and the bar
#      band is identical with the option on and off (largest blob < 4 px)
#   C. the bar WITH its background (transparent false): the same
# Control (--control): light_bar_text = false -- A2 (and A4's progress) fail:
# the text stays dark on the dark backdrop.
source "$(dirname "$0")/lib.sh"
gate_begin lbt
SHELLSRC=${OMARCHY_SHELL:-$HOME/src/omarchy-shell-from-xps}
[ -f "$SHELLSRC/shell.qml" ] || skip "no Omarchy shell at $SHELLSRC (set OMARCHY_SHELL)"
command -v qs >/dev/null || skip "no quickshell (qs)"

# ---------------------------------------------------------------- fixture
FX=$GOUT/fx; mkdir -p "$FX/omarchy" "$FX/bin"; cp -r "$SHELLSRC" "$FX/omarchy/shell"
cat > "$FX/bin/omarchy-bar-text-color" <<'EOF'
#!/bin/sh
# rig stub: the real script picks the text for the wallpaper under the bar
echo "${BAR_TEXT:-$3}"
EOF
chmod 755 "$FX/bin/omarchy-bar-text-color"
python3 -P - "$FX/wall.png" <<'PY'
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
W, H = 1920, 1080
y, x = np.mgrid[0:H, 0:W]
im = Image.fromarray(np.dstack([232 + 18 * np.sin(x / 300.0), 236 + 12 * np.cos(y / 200.0), 245 - 20 * (x / W)]).clip(0, 255).astype("uint8"))
d = ImageDraw.Draw(im)
for cx, cy, r, c in [(400, 300, 260, (250, 214, 200)), (1500, 700, 320, (200, 222, 250)), (1000, 150, 180, (222, 245, 214))]:
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=c)
im.filter(ImageFilter.GaussianBlur(40)).save(sys.argv[1])
PY
chmod -R a+rX "$FX"; mkdir -p "$GOUT/rh"; chmod 777 "$GOUT/rh"
RH=$GOUT/rh/h
# home TRANSPARENT: a fresh rig HOME for one scenario (shell.json's bar.transparent)
mkhome() {
    SU rm -rf "$RH"
    SU mkdir -p "$RH/.config/omarchy" "$RH/.local/state/omarchy/current/theme"
    printf 'accent = "#1e66f5"\nbackground = "#eff1f5"\nforeground = "#4c4f69"\nred = "#d20f39"\n' | SU tee "$RH/.local/state/omarchy/current/theme/colors.toml" >/dev/null
    printf '{"version":1,"bar":{"position":"top","transparent":%s,"centerAnchor":"omarchy.clock","layout":{"left":[{"id":"omarchy.workspaces"}],"center":[{"id":"omarchy.clock","format":"dddd"}],"right":[]}},"plugins":[]}\n' "$1" |
        SU tee "$RH/.config/omarchy/shell.json" >/dev/null
    SU cp "$FX/wall.png" "$RH/.local/state/omarchy/current/background"
    SU chmod -R a+rX "$RH"
}
# scenario TRANSPARENT [BAR_TEXT]: a rig with the Omarchy shell up and its bar mapped
scenario() {
    [ "$_started" = 1 ] && rig_stop
    mkhome "$1"
    rig_start --home "$RH"
    $R win env OMARCHY_PATH="$FX/omarchy" PATH="$FX/bin:/usr/bin" HOME="$RH" ${2:+BAR_TEXT=$2} qs -p "$FX/omarchy/shell/shell.qml" >/dev/null
    wait_for 10 "hq layers | grep -q 'namespace: omarchy-bar,'" || echo "warn: the Omarchy bar never mapped"
    sleep 3   # the bar's first paint and its text-colour pick (120 ms timer + the stub)
    [ "$CONTROL" = 1 ] && cfg '{plugin={hyprdrive={light_bar_text=false}}}'
    $R ptr move 960 600 >/dev/null; sleep 0.3
}
ovw_open() { dbg gesture state | grep -q ' 1 overview'; }

# barstat PNG -> "textL bgL": the clock's text and what is behind it, in the
# bar band (the clock is drawn in the bar's full text colour; the workspace
# numbers are dimmed). textL = the 90th percentile of the text pixels'
# distance from the background, on the side they lie.
barstat() {
    python3 -P - "$1" <<'PY'
import sys
import numpy as np
from PIL import Image
a = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(float)[0:26, 860:1060]
L = 0.2126 * a[..., 0] + 0.7152 * a[..., 1] + 0.0722 * a[..., 2]
bg = float(np.median(L)); d = (L - bg)[np.abs(L - bg) > 25]
t = bg if not d.size else bg + (np.percentile(d, 90) if d.mean() > 0 else np.percentile(d, 10))
print(f"{t:.0f} {bg:.0f}")
PY
}
bandiff() { # largest differing blob in the bar band of two shots
    python3 -P - "$1" "$2" <<'PY'
import sys
import numpy as np
from PIL import Image
a = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)[0:30]
b = np.asarray(Image.open(sys.argv[2]).convert("RGB")).astype(int)[0:30]
m = np.abs(a - b).max(axis=2) > 24
big = 0
if m.any():
    try:
        from scipy import ndimage
        lab, k = ndimage.label(m); big = int(np.bincount(lab.ravel())[1:].max())
    except ImportError:
        big = int(m.sum())
print(big)
PY
}

# ---------------------------------------------------------------- A
scenario true
shot "$GOUT/a_closed.png"; set -- $(barstat "$GOUT/a_closed.png")
check "A1: closed, the bar's text is darker than the wallpaper behind it" "$([ "${1:-0}" -lt "${2:-0}" ] && echo 1)" "text L $1, behind $2"
CL=$1
$R overview >/dev/null; sleep 1.5
check "A2: the overview opened" "$(ovw_open && echo 1)" "$(dbg gesture state)"
REP=$(dbg bartint)
check "A2: measured eligible with the theme's colours" "$(echo "$REP" | grep -q 'eligible=1 coverage=0\.[0-9]* fg=#4c4f69 fgLuma=[0-9.]* light=#eff1f5' && echo 1)" "$REP"
shot "$GOUT/a_open.png"; set -- $(barstat "$GOUT/a_open.png")
check "A2: open, the bar's text is light (L >= 180, >= 100 over the backdrop)" "$([ "${1:-0}" -ge 180 ] && [ $(( ${1:-0} - ${2:-0} )) -ge 100 ] && echo 1)" "text L $1, behind $2"
echo "      (clock text L closed $CL, open $1 over $2; $REP)" | sed 's/error: .*debug: //'
OL=$1
$R overview >/dev/null; sleep 1.5
shot "$GOUT/a_closed2.png"
B=$(bandiff "$GOUT/a_closed.png" "$GOUT/a_closed2.png")
check "A3: closed again, the bar is as before (largest blob < 4 px)" "$([ "${B:-999}" -lt 4 ] && echo 1)" "largest blob $B"

# A4. slowed, turned round mid-way, sampled from inside the rig (one process:
# a sudo per sample would be too slow to see the fade)
cfg '{plugin={hyprdrive={anim_scale=16}}}'; sleep 0.3
S=$GOUT/samp; mkdir -p "$S"; chmod 777 "$S"
cat > "$S/run.sh" <<'EOF'
#!/bin/bash
# as hyprtest: $1 = out dir. Opens; turns round once k passes 0.5 (or, k never
# moving -- the control -- after 120 samples); samples until the close has
# ended (k back at 0), at most 400.
H() { hyprctl --instance "$SIG" "$@"; }
T() { H eval 'hl.dispatch(hl.plugin.hyprdrive.overview("toggle all"))' >/dev/null; }
T; back=0; i=0
while [ $i -lt 400 ]; do
    k=$(H dispatch 'hl.plugin.hyprdrive.debug("bartint")' 2>&1 | grep -o 'k=[0-9.]*' | head -1); k=${k#k=}; k=${k:-0}
    WAYLAND_DISPLAY=$WL grim -g "0,0 1920x30" "$1/f$(printf %03d "$i").png" 2>/dev/null
    echo "$i $k $(date +%s%N)"
    if [ $back = 0 ] && { awk "BEGIN{exit !($k >= 0.5)}" || [ $i -ge 120 ]; }; then T; back=1; j=$i
    elif [ $back = 1 ] && [ "$k" = 0.000 ] && [ $i -gt $((j + 3)) ]; then break; fi
    i=$((i + 1))
done > "$1/k.txt"
EOF
chmod 755 "$S/run.sh"
SU env XDG_RUNTIME_DIR="$RT" SIG="$SIG" WL="$(SU cat "$ST/wl")" bash "$S/run.sh" "$S"
sleep 1.5
KS=$(awk '{print $2}' "$S/k.txt" | tr '\n' ' ')
check "A4: progress k rises past 0.5, turns round before 1, falls to 0; no step > 0.25, values between on the way up" "$(python3 -P -c "
k = [float(x) if x else 0.0 for x in '''$KS'''.split()]
i = max(range(len(k)), key=lambda j: k[j]); up = k[:i + 1]; dn = k[i:]
mono = all(b >= a - 0.02 for a, b in zip(up, up[1:])) and all(b <= a + 0.02 for a, b in zip(dn, dn[1:]))
steps = max(abs(b - a) for a, b in zip(k, k[1:]))
mid = len({round(x, 2) for x in up if 0.05 <= x <= 0.45}) >= 3
print(1 if mono and steps <= 0.25 and mid and 0.5 <= k[i] <= 0.97 and k[-1] == 0.0 else 0)")" "k: $KS"
echo "      (k per sample: $KS)"
check "A4: the overview ended closed" "$(ovw_open || echo 1)" "$(dbg gesture state)"
ovw_open && { $R overview >/dev/null; sleep 1.2; }
# The clock's glyphs, where the closed bar has them (solid: > 60 below the
# wallpaper), followed through every sampled frame: their median L. Median,
# because the desktop card's top edge sweeps through the transparent bar as
# it shrinks (a light line two rows high, under the bar -- not the bar).
TL=$(python3 -P - "$GOUT/a_closed.png" "$GOUT/a_open.png" "$S" <<'PY'
import glob, sys
import numpy as np
from PIL import Image
def L(f):
    a = np.asarray(Image.open(f).convert("RGB")).astype(float)[0:26, 860:1060]
    return a @ [0.2126, 0.7152, 0.0722]
c = L(sys.argv[1]); m = (np.median(c) - c) > 60
t = [np.median(L(f)[m]) for f in sorted(glob.glob(sys.argv[3] + "/f*.png"))]
print(f"{np.median(c[m]):.0f} {np.median(L(sys.argv[2])[m]):.0f} " + " ".join(f"{x:.0f}" for x in t))
PY
)
check "A4: the text fades: no frame steps by > 25% of the closed->open range, the peak is part-way" "$(python3 -P -c "
v = [float(x) for x in '$TL'.split()]; c, o, t = v[0], v[1], v[2:]; rng = abs(o - c) or 1
steps = max(abs(b - a) for a, b in zip(t, t[1:])) if len(t) > 1 else rng
print(1 if t and steps <= 0.25 * rng and c + 0.2 * rng <= max(t) <= o - 0.1 * rng else 0)")" "glyph L closed, open, per frame: $TL"
echo "      (glyph L closed, open, per frame: $TL)"
cfg '{plugin={hyprdrive={anim_scale=1}}}'

# ---------------------------------------------------------------- B, C
unchanged() { # NAME: open, not eligible, the bar the same with the option on and off
    $R overview >/dev/null; sleep 1.5
    local rep b; rep=$(dbg bartint)
    check "$1: open, measured not eligible" "$(echo "$rep" | grep -q 'eligible=0' && echo 1)" "$rep"
    shot "$GOUT/$1_on.png"
    cfg '{plugin={hyprdrive={light_bar_text=false}}}'; sleep 0.3; shot "$GOUT/$1_off.png"
    cfg "{plugin={hyprdrive={light_bar_text=$([ "$CONTROL" = 1 ] && echo false || echo true)}}}"
    b=$(bandiff "$GOUT/$1_on.png" "$GOUT/$1_off.png")
    check "$1: the bar is identical with the option on and off (largest blob < 4 px)" "$([ "${b:-999}" -lt 4 ] && echo 1)" "largest blob $b"
    $R overview >/dev/null; sleep 1.2
}
scenario true '#eff1f5'
unchanged B
scenario false
unchanged C
# hyprtest's files, so the runner can delete a kept log dir
SU chmod -R a+rwX "$GOUT/rh" "$S" 2>/dev/null
gate_end
