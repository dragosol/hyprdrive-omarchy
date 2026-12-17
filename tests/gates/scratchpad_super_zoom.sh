#!/usr/bin/env bash
# scratchpad_super_zoom -- a scratchpad on Mosaic's infinite canvas zooms out under a held Super, as a desktop does (general:scratchpad_super_zoom).
#
# Owner, fedora, 2026-12-17: "in scratchpad, holding super and moving mouse
# also enables zoomed out mode so i can see all my infinite canvas windows".
# Before, superMove returned whenever a special was shown: only titles came up.
#
# Steps (one rig, infinite canvas, all directions, four 900x700 windows moved
# into special:scratchpad -- more than the 1920x1080 screen holds):
#   0. the scratchpad is shown and at least one of its windows lies off screen
#   1. Super held and the pointer moved: every window's DRAWN box lies inside
#      the screen (frame: zoomed.png)
#   2. zoomed out, a click on empty space at the screen's left edge does NOT
#      close the scratchpad (general:scratchpad_click_out yields to the zoom)
#   3. Super let go: the scratchpad is still shown, and its windows are drawn
#      where the layout has them again
#   4. general:scratchpad_super_zoom = false: Super held and moved, a window
#      is still drawn off screen (no zoom)
# Control: the build before this change (GATE_SO=<old build>): 1 fails there.
source "$(dirname "$0")/lib.sh"
gate_begin spzm
rig_start
cfg '{general={layout="mosaic"}, plugin={hyprdrive={mosaic={spawn_at_cursor=false, infinite_canvas=true, canvas_directions="all"}}}}'
go 1
F=$GOUT/frames; mkdir -p "$F"; chmod 755 "$F"

sp() { J monitors | jq -r '.[0].specialWorkspace.name'; }
drawn() { dbg windows | awk -v C="$1" '$1==C {for(i=1;i<=NF;i++){if($i=="pos")p=$(i+1); if($i=="size")s=$(i+1)}; split(p,a,"/"); split(s,b,"/"); split(a[1],xy,","); split(b[1],wh,"x"); print xy[1], xy[2], wh[1], wh[2]; exit}'; }
inside() { local x y w h; read -r x y w h <<< "$1"; [ -n "$h" ] && [ "$x" -ge 0 ] && [ "$y" -ge 0 ] && [ $((x + w)) -le 1920 ] && [ $((y + h)) -le 1080 ] && echo 1 || echo 0; }
alldrawn() { Z=""; zin=1; for c in spa spb spc spd; do local d; d=$(drawn $c); Z="$Z $c=${d// /,}"; [ "$(inside "$d")" = 1 ] || zin=0; done; }
zoom_out() { $R ptr move 960 540 >/dev/null; sleep 0.3; $R down Super >/dev/null; $R ptr move 990 560 >/dev/null; sleep 0.1; $R ptr move 1020 580 >/dev/null; sleep 1.6; }

$R ptr move 960 540 >/dev/null
for c in spa spb spc spd; do kexec $c 900 700; done; settle 4 geom
for c in spa spb spc spd; do ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of $c)]], workspace = \"special:scratchpad\", follow = false }))"; done
sleep 0.6
ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'; settle 4 geom
alldrawn
check "0: scratchpad shown, a window of it off screen" "$([ "$(sp)" = special:scratchpad ] && [ $zin = 0 ] && echo 1)" "sp=$(sp) $Z | $(geom)"

# ---- 1. zoomed out
zoom_out
alldrawn
shot "$F/zoomed.png"
check "1: Super held and moved: every scratchpad window drawn inside the screen" "$zin" "$Z"

# ---- 2. a click on empty space while zoomed
$R ptr move 3 540 >/dev/null; sleep 0.2; $R ptr seq "down" "wait 60" "up" >/dev/null 2>&1; sleep 0.6
check "2: zoomed out, a click on empty space keeps the scratchpad" "$(is "$(sp)" special:scratchpad)" "sp=$(sp)"

# ---- 3. Super let go
$R up Super >/dev/null; sleep 1.6
alldrawn
check "3: Super let go: the scratchpad still shown, zoomed back in (a window off screen again)" "$([ "$(sp)" = special:scratchpad ] && [ $zin = 0 ] && echo 1)" "sp=$(sp) $Z"

# ---- 4. the setting off
cfg '{plugin={hyprdrive={general={scratchpad_super_zoom=false}}}}'; sleep 0.3
zoom_out
alldrawn
check "4: scratchpad_super_zoom off: no zoom (a window still off screen)" "$(is $zin 0)" "$Z"
$R up Super >/dev/null; sleep 0.5

gate_end
